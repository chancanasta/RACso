#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

#include "dsp/Arpeggiator.h"
#include "dsp/ChordMemory.h"
#include "dsp/HostTransport.h"
#include "dsp/Lfo.h"
#include "dsp/Limiter.h"
#include "dsp/ModMatrix.h"
#include "dsp/ParamSnapshot.h"
#include "dsp/Voice.h"
#include "dsp/fx/Chorus.h"
#include "dsp/fx/FdnReverb.h"
#include "dsp/fx/FxCommon.h"
#include "dsp/fx/StereoDelay.h"

namespace racso
{
class VoiceManager;
class WaveBank;

// The synth engine: MIDI -> voice manager -> output gain -> safety limiter.
//
// process() splits the block into sub-blocks of at most kSubBlock samples, also split at every
// MIDI event position, so events are sample-accurate. Per sub-block it advances the parameter
// smoothers (juce::SmoothedValue, 20 ms) toward the snapshot, resolves tempo-synced rates (host
// BPM whenever the host reports one, else tempo.internal), runs the two global (mono) LFOs, fills the
// global mod sources and renders the voices. Choice / int / bool parameters apply immediately.
// The output gain (out.volume) is smoothed per sample, then the safety limiter runs.
//
// MIDI note routing: key -> master-octave transpose -> chord expansion (chord.on and a stored
// chord; while the chord memory is learning, notes pass through unexpanded and are captured) ->
// arpeggiator (arp.on) -> voice manager. A per-key record remembers the notes each key-down
// produced, and per-note reference counts make shared chord notes safe, so a key-up releases
// exactly what its key-down started. The arp emits sample-offset events that are applied inside
// the sub-block. While the arp is on, the sustain pedal acts as an arp hold instead of reaching
// the voices. Toggling the arp hands held keys over without stuck or lost notes.
//
// DC: the stereo voice sum first passes a ~5 Hz DC blocker (fx::DcBlocker, one per channel), so
// hard sync's truncated cycles (and any other offset) never reach the FX feedback paths, the
// limiter or the output. The delay ducker follows the voice sum after the blocker (the dry signal
// as heard, without an offset that would hold the ducker down).
//
// FX: chorus -> stereo delay -> FDN reverb run on the stereo voice sum, before the master volume
// and the safety limiter. The globally computed FX mix offsets (mod matrix + macros) are passed to
// the effects as `mixOffset`. Synced delay times resolve with the host BPM whenever the host reports one
// (also while it is stopped), else tempo.internal (same rule as the LFOs). The delay's ducking envelope follows the dry voice
// sum (10 ms / 250 ms). Each effect fades over 10 ms when toggled and is cleared once fully
// off. The globally computed FX mod offsets are also available through globalMod().
//
// Threading: the constructor allocates (wave bank, 64-voice manager on the heap); prepare() may
// be called again at any time from the message thread (not concurrently with process()); it
// allocates the FX delay buffers for the given sample rate; process() is allocation- and lock-free.
class Engine
{
public:
    static constexpr int kSubBlock = 32;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void prepare(double sampleRate, int maxBlock);
    void process(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, const ParamSnapshot& snapshot,
                 const HostTransport& transport);

    // Patch change (any non-audio thread): at the start of the next block the engine steals every
    // voice with VoiceManager::allSoundOff() (short fade), forgets held keys / chord expansion and
    // silences the arpeggiator, so no note of the old patch survives and none gets stuck.
    // For kPatchFadeSeconds after that the caller should keep handing process() the snapshot it
    // had before the patch (see patchFadeBusy()), so the fading voices are not hit by the new
    // patch's un-smoothed choice parameters mid-fade. A custom wave set staged on the WaveBank
    // (WaveBank::stageCustom) goes live only after the fade; request the fade BEFORE staging.
    static constexpr double kPatchFadeSeconds = 0.005;
    void requestPatchFade() noexcept { patchFadeRequest_.store(true, std::memory_order_seq_cst); }
    // Audio thread: true while a requested fade is pending or still running.
    bool patchFadeBusy() const noexcept
    {
        return patchFadeHold_ > 0 || patchFadeRequest_.load(std::memory_order_seq_cst);
    }

    // Audio thread, before the first process() after the host had the plug-in bypassed (its MIDI,
    // including note-offs, never arrived): steals every voice, forgets held keys / chord expansion /
    // the pedal, silences the arpeggiator and clears the FX tails, the DC blocker, the ducker and the
    // limiter, so nothing stuck or stale resumes. Controllers (wheel, bend, ...) keep their values.
    void flushAfterBypass() noexcept;

    WaveBank& waveBank() noexcept { return *bank_; }
    const WaveBank& waveBank() const noexcept { return *bank_; }
    const VoiceManager& voices() const noexcept { return *vm_; }
    const GlobalModOffsets& globalMod() const noexcept { return globalMod_; }
    ChordMemory& chordMemory() noexcept { return chord_; }
    const ChordMemory& chordMemory() const noexcept { return chord_; }

    // Diagnostics (render tool / tests): the largest |sample| seen just before the safety limiter
    // since the last call, which resets it. A value above SafetyLimiter::kThreshold means the
    // limiter engaged. Written by the audio thread; read it on that thread or after processing.
    float takePreLimiterPeak() const noexcept { return preLimiterPeak_.exchange(0.0f, std::memory_order_relaxed); }

private:
    using Linear = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;
    using Multiplicative = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;

    // Continuous parameters that would zipper if stepped.
    struct Smoothers
    {
        Linear shape[2], pw[2], fine, balance, ring, noise, res, sep, drive, keytrack, envAmt, lfoAmt,
            fenvToPitch, lfoToPitch[2];
        Multiplicative cutoff;
        Linear slotAmt[8], macroAmt[16], macroValue[4];
    };

    void handleMidi(const uint8_t* data, int size) noexcept;
    void renderSubBlock(float* L, float* R, int n, const ParamSnapshot& s) noexcept;
    void setSmootherTargets(const ParamSnapshot& s, bool snap) noexcept;
    void resetSmoothers() noexcept;
    void renderRange(float* L, float* R, int from, int to, const ParamSnapshot& s) noexcept;

    // Note routing (see the class comment).
    static constexpr int kMaxChord = 8;
    struct KeyRec
    {
        uint8_t n = 0; // 0: key is up
        std::array<uint8_t, kMaxChord> notes{};
    };
    void pressKey(int key, float vel) noexcept;
    void releaseKey(int key) noexcept;
    void clearKeys() noexcept;
    void refNote(int note, float vel) noexcept;
    void unrefNote(int note) noexcept;
    void routeOn(int note, float vel) noexcept;
    void routeOff(int note) noexcept;
    void setPedal(bool down) noexcept;
    void setArpActive(bool on) noexcept;
    void applyArpEvent(const ArpEvent& e) noexcept;

    std::unique_ptr<WaveBank> bank_;
    std::unique_ptr<VoiceManager> vm_;
    ModMatrix matrix_;
    SafetyLimiter limiter_;
    Chorus chorus_;
    StereoDelay delay_;
    FdnReverb reverb_;
    fx::DcBlocker dcBlock_[2];  // ~5 Hz high-pass on the voice sum (L, R), before the ducker and the FX
    fx::EnvelopeFollower duckEnv_;
    DelayParams delayRes_; // delay settings with tempo-synced times resolved to seconds
    Lfo globalLfo_[2];
    float globalLfoVal_[2] = { 0.0f, 0.0f };
    float globalSrc_[static_cast<int>(ModSrc::Count)] = {};
    GlobalModOffsets globalMod_;
    VoiceParams vp_;
    std::array<ModSlot, 8> slots_{};
    std::array<MacroAssign, 16> macros_{};
    std::array<float, 4> macroValues_{};
    Smoothers sm_;
    Linear outGain_;

    // MIDI state. The raw controller values are one-pole smoothed (kControllerSmoothSeconds, once per
    // sub-block) into the *Smooth_ values that feed the mod matrix and the pitch, so 7-bit steps do
    // not zipper.
    static constexpr double kControllerSmoothSeconds = 0.005;
    float wheel_ = 0.0f, aftertouch_ = 0.0f, expression_ = 0.0f, bend_ = 0.0f; // bend -1..1
    float wheelSmooth_ = 0.0f, aftertouchSmooth_ = 0.0f, expressionSmooth_ = 0.0f, bendSmooth_ = 0.0f;
    double controllerRate_ = 1.0 / (kControllerSmoothSeconds * 48000.0); // 1 / smoothing time in samples
    std::array<KeyRec, 128> keys_{};     // incoming key -> notes its key-down produced
    std::array<uint8_t, 128> noteRef_{}; // note -> number of keys currently holding it
    std::array<float, 128> noteVel_{};
    int keysDown_ = 0;
    bool pedalDown_ = false;
    bool chordOn_ = false;
    int masterOctave_ = 0;
    bool lfoRetrig_[2] = { false, false };
    bool lfoPoly_[2] = { true, true };

    // Arpeggiator / chord memory.
    Arpeggiator arp_;
    ChordMemory chord_;
    std::vector<ArpEvent> arpOut_;
    std::vector<int> chordTmp_;
    bool arpActive_ = false;
    HostTransport arpHost_;
    int64_t arpClock_ = 0;      // running sample clock handed to the arp
    int64_t arpBlockClock_ = 0; // arpClock_ at the start of the current block

    std::atomic<bool> patchFadeRequest_ { false };
    mutable std::atomic<float> preLimiterPeak_ { 0.0f }; // diagnostics only (takePreLimiterPeak)
    int patchFadeHold_ = 0; // samples left in the current patch fade (audio thread)

    double sampleRate_ = 48000.0;
    bool prepared_ = false;
    bool firstBlock_ = true; // snap smoothers to the snapshot instead of ramping from stale values
};
} // namespace racso
