#pragma once

#include <algorithm>
#include <cmath>

#include "dsp/FloatChecks.h"

namespace racso
{
// Output safety limiter (stereo-linked, no lookahead).
//
// A peak envelope follows max(|L|, |R|) with instant attack and ~100 ms exponential release.
// Below the threshold (-1 dBFS) the gain is exactly 1, so quieter signals pass bit-exact. Above
// it the envelope is mapped through a soft knee
//     f(e) = t + (c - t) * tanh((e - t) / (c - t))
// (slope 1 at the threshold, asymptotic to the ceiling c = -0.1 dBFS) and the gain is f(e) / e.
// Because the envelope never falls below the current peak, |out| <= f(env) < c: the output can
// never reach 0 dBFS, even for the 3-6x peaks of a self-oscillating filter. Non-finite samples are
// replaced by 0.
class SafetyLimiter
{
public:
    static constexpr float kThreshold = 0.89125094f; // -1 dBFS
    static constexpr float kCeiling = 0.98855309f;   // -0.1 dBFS

    void prepare(double sampleRate) noexcept
    {
        releaseCoef_ = static_cast<float>(std::exp(-1.0 / (0.1 * sampleRate)));
        env_ = 0.0f;
    }

    void reset() noexcept { env_ = 0.0f; }

    void process(float* L, float* R, int n) noexcept
    {
        constexpr float range = kCeiling - kThreshold;
        for (int i = 0; i < n; ++i)
        {
            // A non-finite sample (a runaway filter, a bad host buffer) becomes silence: it must not
            // drive the envelope to infinity or turn into NaN through inf * 0. (isFiniteBits keeps
            // working under /fp:fast, where std::isfinite may be folded away.)
            if (!isFiniteBits(L[i]))
                L[i] = 0.0f;
            if (!isFiniteBits(R[i]))
                R[i] = 0.0f;
            const float a = std::max(std::abs(L[i]), std::abs(R[i]));
            env_ = std::max(a, env_ * releaseCoef_);
            if (env_ <= kThreshold)
                continue;
            const float shaped = kThreshold + range * std::tanh((env_ - kThreshold) / range);
            const float g = shaped / env_;
            L[i] *= g;
            R[i] *= g;
        }
        if (env_ < 1.0e-12f)
            env_ = 0.0f; // no denormal tail
    }

private:
    float releaseCoef_ = 0.9998f;
    float env_ = 0.0f;
};
} // namespace racso
