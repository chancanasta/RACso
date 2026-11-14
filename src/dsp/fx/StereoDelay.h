#pragma once

#include "dsp/fx/FxCommon.h"
#include "dsp/fx/FxParams.h"

namespace racso
{
// Stereo delay, up to 2.0 s per side.
//
// The engine resolves tempo-synced times to seconds (DelayParams::timeL / timeR; `sync` and the
// divisions are ignored here). Signal path per channel:
//   write(in + feedback * HP(LP(tap)))   tap = fractional (cubic Hermite) read at the delay time
//   wet = tap * duckGain
// The feedback path has a 1-pole low-pass and a 1-pole high-pass; both are unity gain in their
// passbands and the feedback is capped at 0.95, so the loop gain stays below 1. Ping-pong cross
// feeds: the input is summed to mono into the left line, the left tap feeds the right line and the
// right tap feeds the left line. The ping-pong amount is smoothed, so toggling it does not click.
//
// The delay time is smoothed with a ~70 ms one-pole (the read position glides, so there is no
// jump; changes sound like a tape-style pitch sweep rather than a click). Feedback, mix and the
// duck gain are smoothed too. Ducking: wet gain = 1 - duck * min(1, env * 4), where `env` is the
// envelope (10 ms / 250 ms) of the dry synth signal supplied by the caller once per sub-block.
//
// Output = dry + wet * mix (mix + mixOffset clamped to 0..1): the dry signal always stays at unity
// (so ducking never mutes the played note) and mix 0 is bit-exact dry. Toggling .on fades the wet
// send over 10 ms; once fully off the effect is skipped and its buffers are cleared (no stale tail
// on re-enable).
class StereoDelay
{
public:
    static constexpr float kMaxSeconds = 2.0f;

    void prepare(double sampleRate, int maxBlock);
    void reset();
    void process(float* L, float* R, int n, const DelayParams& p, float mixOffset, float inputEnvelope);

private:
    void clearState() noexcept;

    double sr_ = 48000.0;
    fx::DelayLine line_[2];
    float lp_[2] = { 0.0f, 0.0f };   // feedback low-pass state
    float hpLp_[2] = { 0.0f, 0.0f }; // high-pass = x - low-pass(x) state
    fx::Smoothed timeSamples_[2], feedback_, pingpong_, mix_, duckGain_;
    fx::BypassFade fade_;
    float timeCoef_ = 0.0003f, smoothCoef_ = 0.001f, duckCoef_ = 0.004f;
    bool init_ = true;
    bool cleared_ = true;
    bool snapTime_ = true;
};
} // namespace racso
