#pragma once

#include <array>
#include <cstdint>

#include "dsp/Choices.h"
#include "dsp/DualFilter.h"
#include "dsp/Envelope.h"
#include "dsp/HalfBand.h"
#include "dsp/Lfo.h"
#include "dsp/ModTypes.h"
#include "dsp/Noise.h"
#include "dsp/Oscillator.h"
#include "dsp/WaveBank.h"

namespace racso
{
class ModMatrix;

struct LfoParams
{
    float hz = 1.0f;
    LfoWave wave = LfoWave::Sine;
    float fade = 0.0f; // seconds
    bool retrig = true;
    bool poly = true; // false: the engine computes one shared LFO (passed as globalLfo)
};

// Per-sub-block parameter snapshot for one voice.
struct VoiceParams
{
    Waveform wave[2] = { Waveform::Saw, Waveform::Saw };
    float shape[2] = { 0.0f, 0.0f }; // 0..1 morph
    float pw[2] = { 0.5f, 0.5f };
    int osc2Octave = 0, osc2Semi = 0;
    float osc2FineCents = 0.0f;
    bool sync = false; // osc2 hard-synced to osc1
    float balance = 0.0f; // 0 = osc1 only, 1 = osc2 only (linear crossfade)
    float ring = 0.0f;    // 0..1 level of osc1 * osc2
    float noise = 0.0f;   // 0..1
    NoiseType noiseType = NoiseType::White;
    FilterMode fmode = FilterMode::LP24;
    float cutoffHz = 20000.0f, res = 0.0f, sepOct = 0.0f, driveDb = 0.0f;
    float keytrack = 0.0f; // 1 = cutoff follows pitch 1:1 around note 60
    float envAmt = 0.0f;   // -1..1, x5 octaves at full filter env
    float lfoAmt = 0.0f;   // -1..1, x3 octaves at full LFO
    int lfoSrc = 0;        // filter LFO: 0 = LFO1, 1 = LFO2
    EnvParams fenv, aenv;  // velAttackScale / velReleaseScale are set by the voice
    float menvA = 0.01f, menvD = 0.3f;
    ModEnvMode menvMode = ModEnvMode::AD;
    float velEnvAmt = 0.0f;  // 0..1: filter env amount from fixed (0) to fully velocity-scaled (1)
    float velAttack = 0.0f;  // 0..1: higher velocity -> shorter attack (x4..x1/4 at 1)
    float velRelease = 0.0f; // 0..1: higher velocity -> longer release (x1/4..x4 at 1)
    float velAmp = 0.0f;     // 0..1: amplitude from fixed (0) to fully velocity-scaled (1)
    float fenvToPitch = 0.0f;              // semitones at full filter env
    float lfoToPitch[2] = { 0.0f, 0.0f };  // semitones at full LFO
    LfoParams lfo[2];
    float pan = 0.0f;  // -1..1
    float bend = 0.0f; // pitch bend in semitones (already scaled by the bend range)

    // Modulation. With `matrix` set, every control tick the voice copies `globalSrc` (this
    // block's global source values: mono LFOs, wheel, aftertouch, expression, bend, macros;
    // per-voice entries 0), fills in its own per-voice sources (filter / amp / mod env 0..1,
    // velocity 0..1, key pitch (pitch - 60) / 60 clamped to +-1, random-per-note -1..1, and LFO
    // 1/2 when poly) and asks the matrix for its offsets. `mod` is a static offset added on top
    // (zero in the engine; tests use it to drive destinations directly without a matrix).
    const ModMatrix* matrix = nullptr;
    float globalSrc[static_cast<int>(ModSrc::Count)] = {};
    VoiceModOffsets mod;
};

// One synth voice: 2 oscillators + ring + noise -> dual filter -> amp env -> equal-power pan.
//
// Rates: below a 96 kHz host rate the voice generates at 2x the host rate and decimates with a
// polyphase half-band filter (no upsampler needed: everything is generated at the internal
// rate). At 96 kHz and above it runs at 1x.
//
// Control rate: pitch, cutoff, the filter / mod envelopes and the LFOs are updated every
// `ctrlInterval` internal samples (~12 kHz control rate at every host rate); the oscillators,
// filter, noise and amp envelope run per internal sample. The control countdown persists
// across render() calls, so output is independent of the block size.
//
// Gain staging: the oscillator / ring / noise mix is scaled by kMixGain = 0.5 before the
// filter (headroom below the filter's soft output limiter, knee 1.0) and the filtered signal by
// kOutGain = sqrt(2) after it, which cancels the -3 dB of the centred equal-power pan. A single
// full-level saw with an open filter therefore peaks at ~0.5 (-6 dBFS) per channel. A
// self-oscillating filter (res 1) can reach ~3 before kOutGain: the engine must leave headroom.
//
// Noise: white noise power spreads over the whole internal bandwidth, so at 2x it would be
// ~3 dB quieter in the audible band than at 1x/48 kHz. White noise is scaled by
// sqrt(internalRate / 48000) so its audible-band level matches at every host rate. Pink noise
// is not rescaled (its power is concentrated at low frequencies).
class Voice
{
public:
    void prepare(double hostRate, const WaveBank* bank);

    // pitchSemis is the starting pitch in MIDI-note semitones (includes unison detune / the glide
    // start). From idle the oscillators, filter, decimator and envelopes start clean; on an
    // active voice the envelopes retrigger from their current level (no click). The seed is
    // hashed before seeding the LFOs, the noise and the per-note random value.
    void start(int note, float velocity, float pitchSemis, uint32_t seed);

    // Glides linearly (in semitones) to `semis`. Time: takes glideSeconds; Rate: glideSeconds
    // per octave of distance. glideSeconds <= 0 jumps. Also clears a setOscPitch() override.
    void setTargetPitch(float semis, float glideSeconds, GlideType type);

    // Duo mode: sets oscillator `osc` (0/1) to its own pitch, replacing the voice pitch for that
    // oscillator until the next start()/setTargetPitch(). Glides like setTargetPitch (from the
    // oscillator's current pitch, or the voice pitch when it was not overridden yet);
    // glideSeconds <= 0 jumps. While overridden, keytrack follows the mean of the two oscillator
    // pitches.
    void setOscPitch(int osc, float semis, float glideSeconds = 0.0f, GlideType type = GlideType::Time);

    // Static pan added to VoiceParams.pan (-1..1 total, clamped): the voice manager's per-voice
    // unison spread / pan mode. Survives start().
    void setPanOffset(float pan) noexcept { panOffset_ = pan; }

    // Gives this voice its own LFO random sequence (call after prepare()): free-running LFOs
    // (retrig off) keep their sequence across notes, so voices would otherwise share one.
    void setLfoSeed(uint32_t seed) noexcept;

    // Current glided pitch (semitones, latest control tick) and the pitch oscillator `osc`
    // (0/1) is playing at before its offsets (the voice pitch unless setOscPitch() overrode it).
    float currentPitch() const noexcept { return static_cast<float>(pitch_); }
    float oscPitch(int osc) const noexcept
    {
        const int i = osc != 0 ? 1 : 0;
        return static_cast<float>(oscOverride_[i] ? oscCur_[i] : pitch_);
    }

    void release();
    void steal(); // 3 ms linear fade, then idle
    bool active() const noexcept { return aenv_.active(); }
    int note() const noexcept { return note_; }
    float level() const noexcept { return aenv_.level(); }

    // Adds the voice's output to L and R (callers clear the buffers). globalLfo: 2 values used
    // for LFOs with poly == false (may be null: then 0).
    void render(float* L, float* R, int n, const VoiceParams& p, const float* globalLfo);

    // Per-voice modulation source values (latest control tick), for the mod matrix.
    float filterEnvValue() const noexcept { return fenvVal_; }
    float ampEnvValue() const noexcept { return aenv_.level(); }
    float modEnvValue() const noexcept { return menvVal_; }
    float lfoValue(int i) const noexcept { return lfoVal_[i & 1]; }
    float velocity() const noexcept { return velocity_; }
    float randomPerNote() const noexcept { return random_; }

    int oversampling() const noexcept { return os_; }
    double internalRate() const noexcept { return internalRate_; }

private:
    static constexpr int kChunk = 64;            // output samples per inner chunk
    static constexpr float kMixGain = 0.5f;      // pre-filter headroom
    static constexpr float kOutGain = 1.41421356f; // cancels the centred pan's -3 dB

    void computeModOffsets(const VoiceParams& p) noexcept;
    void controlTick(const VoiceParams& p, const float* globalLfo) noexcept;
    float renderInternalSample(const VoiceParams& p, const float* globalLfo) noexcept;

    const WaveBank* bank_ = nullptr;
    double hostRate_ = 48000.0, internalRate_ = 96000.0, ctrlRate_ = 12000.0;
    int os_ = 2;
    int ctrlInterval_ = 8, ctrlCountdown_ = 0;

    Oscillator osc_[2];
    Waveform wave_[2] = { Waveform::Saw, Waveform::Saw };
    Noise noise_;
    DualFilter filter_;
    Envelope fenv_, aenv_;
    ModEnvelope menv_;
    Lfo lfo_[2];
    HalfBandDecimator decim_;

    int note_ = -1;
    float velocity_ = 1.0f;
    float random_ = 0.0f;
    float velAttackScale_ = 1.0f, velReleaseScale_ = 1.0f;

    // Pitch state (semitones).
    double pitch_ = 60.0, targetPitch_ = 60.0, glideStep_ = 0.0;
    bool oscOverride_[2] = { false, false };
    double oscCur_[2] = { 60.0, 60.0 }, oscTarget_[2] = { 60.0, 60.0 }, oscStep_[2] = { 0.0, 0.0 };
    float panOffset_ = 0.0f;

    // Values computed at the control tick.
    EnvParams aenvParams_;
    float fenvVal_ = 0.0f, menvVal_ = 0.0f;
    float lfoVal_[2] = { 0.0f, 0.0f };
    VoiceModOffsets modOff_; // this tick's offsets (matrix + VoiceParams.mod)
    double inc_[2] = { 0.0, 0.0 };
    float g1_ = 1.0f, g2_ = 0.0f, ringGain_ = 0.0f, noiseGain_ = 0.0f, ampGain_ = 1.0f;
    bool sync_ = false;
    float panL_ = 0.70710678f, panR_ = 0.70710678f;
    float noiseNorm_ = 1.0f;
    bool lfoRetrig_[2] = { true, true }; // from the last render() call's params
};
} // namespace racso
