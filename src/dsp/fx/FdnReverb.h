#pragma once

#include <array>

#include "dsp/fx/FxCommon.h"
#include "dsp/fx/FxParams.h"

namespace racso
{
// 8-line feedback delay network reverb.
//
//   in (L+R)/2 -> pre-delay (0..200 ms) -> injected into the 8 lines
//   each line i: x = delayed read; v = damp(g_i * x); the 8 values are mixed by the Householder
//   matrix H = I - (2/8) * 1 * 1^T (orthogonal, so the loop is lossless apart from g_i and the
//   damping) and written back with the input added. Output L / R are signed sums of the v_i with
//   different sign patterns (decorrelated channels).
//
//  - Line lengths: 8 distinct primes (so mutually prime) near 30, 37, 44, 53, 64, 78, 97 and
//    120 ms at size 1 (rate-scaled), multiplied by 0.25 + 0.75 * size. The scale is smoothed
//    (~200 ms) and interpolated per sample with cubic reads, so size changes glide.
//  - RT60: g_i = 10^(-3 L_i / (decay * sr)) with the *current* line length L_i (updated every 16
//    samples from a smoothed decay).
//  - Damping: 1-pole low-pass per line inside the loop (unity DC gain), cutoff from ~18.8 kHz
//    (damping 0) to 800 Hz (damping 1).
//  - Modulation: two lines (1 and 4) are read at a sine-modulated position, +-8 samples * mod at
//    ~0.27 / 0.41 Hz.
//
// Output = dry + wet * mix (mix + mixOffset clamped to 0..1; dry stays at unity). Toggling .on
// fades the wet send over 10 ms; fully off the effect is skipped and cleared. Denormals: the damping states and the
// line writes are flushed when tiny.
class FdnReverb
{
public:
    static constexpr int kLines = 8;
    static constexpr int kChunk = 16;
    static constexpr float kMaxPredelay = 0.2f;

    void prepare(double sampleRate, int maxBlock);
    void reset();
    void process(float* L, float* R, int n, const ReverbParams& p, float mixOffset);

private:
    void clearState() noexcept;

    double sr_ = 48000.0;
    std::array<fx::DelayLine, kLines> line_;
    fx::DelayLine pre_;
    std::array<float, kLines> baseLen_{}; // samples at size 1
    std::array<float, kLines> damp_{};
    std::array<float, kLines> gain_{};
    double modPhase_[2] = { 0.0, 0.25 };
    fx::Smoothed scale_, decay_, damping_, predelay_, mix_;
    fx::BypassFade fade_;
    float chunkCoef_ = 0.01f, mixCoef_ = 0.001f, preCoef_ = 0.0005f;
    bool init_ = true;
    bool cleared_ = true;
};
} // namespace racso
