#pragma once

#include <array>
#include <memory>

#include <juce_audio_basics/juce_audio_basics.h>

#include "dsp/Lfo.h"
#include "dsp/Limiter.h"
#include "dsp/ModMatrix.h"
#include "dsp/ParamSnapshot.h"
#include "dsp/Voice.h"

namespace racso
{
class VoiceManager;
class WaveBank;

struct HostTransport
{
    bool playing = false;
    double bpm = 120.0;
    double ppqPosition = 0.0;
};

// The synth engine: MIDI -> voice manager -> output gain -> safety limiter.
//
// process() splits the block into sub-blocks of at most kSubBlock samples, also split at every
// MIDI event position, so events are sample-accurate. Per sub-block it advances the parameter
// smoothers (juce::SmoothedValue, 20 ms) toward the snapshot, resolves tempo-synced rates (host
// BPM while the host plays, else tempo.internal), runs the two global (mono) LFOs, fills the
// global mod sources and renders the voices. Choice / int / bool parameters apply immediately.
// The output gain (out.volume) is smoothed per sample, then the safety limiter runs.
//
// Arp / chord / FX hooks are no-ops until Tasks 10-11. The globally computed FX mod offsets are
// available through globalMod().
//
// Threading: the constructor allocates (wave bank, 64-voice manager on the heap); prepare() may
// be called again at any time from the message thread (not concurrently with process()) and
// does not allocate; process() is allocation- and lock-free.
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

    WaveBank& waveBank() noexcept { return *bank_; }
    const VoiceManager& voices() const noexcept { return *vm_; }
    const GlobalModOffsets& globalMod() const noexcept { return globalMod_; }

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

    std::unique_ptr<WaveBank> bank_;
    std::unique_ptr<VoiceManager> vm_;
    ModMatrix matrix_;
    SafetyLimiter limiter_;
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

    // MIDI state.
    float wheel_ = 0.0f, aftertouch_ = 0.0f, expression_ = 0.0f, bend_ = 0.0f; // bend -1..1
    std::array<int8_t, 128> keyMap_{}; // incoming key -> note sent to the voice manager (-1: none)
    int keysDown_ = 0;
    int masterOctave_ = 0;
    bool lfoRetrig_[2] = { false, false };
    bool lfoPoly_[2] = { true, true };

    double sampleRate_ = 48000.0;
    bool prepared_ = false;
    bool firstBlock_ = true; // snap smoothers to the snapshot instead of ramping from stale values
};
} // namespace racso
