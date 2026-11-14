#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace racso
{

// Soft limiter that is exactly linear for |x| <= knee and approaches +-(knee + range)
// asymptotically (C1-continuous at the knee). Used to keep resonant state and outputs bounded
// by construction.
inline float softLimit(float x, float knee, float range) noexcept
{
    const float a = std::abs(x);
    if (a <= knee)
        return x;
    return std::copysign(knee + range * std::tanh((a - knee) / range), x);
}

// Zavalishin topology-preserving-transform state variable filter (trapezoidal integrators).
//
// Damping k = sqrt(2) * (1 - 1.02 * res):
//   res 0    -> k = sqrt(2)  (Butterworth, Q = 0.707)
//   res ~.98 -> k = 0        (undamped)
//   res 1    -> k = -0.028   (slightly negative damping: self-oscillation)
// Negative damping alone would be unstable, so both integrator states pass through softLimit()
// (linear below |kStateKnee| = 4, asymptote kStateKnee + kStateRange = 6). The filter is
// therefore bounded by construction and a self-oscillating filter settles into a sustained,
// softly clipped limit cycle. The limiter is transparent (state-limiter error below -40 dB) for
// a full-scale (0 dBFS) sine through LP24 at res <= 0.5; it starts to engage on full-scale
// signals at higher resonance, where the resonant peak (gain ~ Q per stage) pushes the integrator
// states past the knee: it then compresses the resonant peak (a soft-saturating resonance), e.g.
// res 0.9 / 0 dBFS at the cutoff is compressed by several dB. Lower-level input stays linear
// further up (the states scale with the input amplitude).
//
// Stability: cutoff is clamped to [10 Hz, 0.49 * sr]; res is clamped to [0, 1].
// set() costs one tan() and is safe to call every sample (unchanged arguments return early).
class Svf
{
public:
    struct Out
    {
        float lp, bp, hp;
    };

    void reset() noexcept
    {
        ic1eq = 0.0f;
        ic2eq = 0.0f;
        flip = 1.0e-20f;
    }

    void set(float cutoffHz, float res01, double sampleRate) noexcept
    {
        if (cutoffHz == lastCutoff && res01 == lastRes && sampleRate == lastSr)
            return;
        lastCutoff = cutoffHz;
        lastRes = res01;
        lastSr = sampleRate;

        const double fc = std::clamp(static_cast<double>(cutoffHz), 10.0, 0.49 * sampleRate);
        const double res = std::clamp(static_cast<double>(res01), 0.0, 1.0);
        const double g = std::tan(std::numbers::pi * fc / sampleRate);
        const double kd = std::numbers::sqrt2 * (1.0 - 1.02 * res);
        k = static_cast<float>(kd);
        a1 = static_cast<float>(1.0 / (1.0 + g * (g + kd)));
        a2 = static_cast<float>(g) * a1;
        a3 = static_cast<float>(g) * a2;
    }

    Out process(float x) noexcept
    {
        // +-1e-20 alternating offset keeps the states out of the denormal range.
        flip = -flip;
        x += flip;

        const float v3 = x - ic2eq;
        const float v1 = a1 * ic1eq + a2 * v3;
        const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = softLimit(2.0f * v1 - ic1eq, kStateKnee, kStateRange);
        ic2eq = softLimit(2.0f * v2 - ic2eq, kStateKnee, kStateRange);
        return { v2, v1, x - k * v1 - v2 };
    }

    static constexpr float kStateKnee = 4.0f;
    static constexpr float kStateRange = 2.0f;

private:
    float ic1eq = 0.0f, ic2eq = 0.0f;
    float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, k = 1.41421356f;
    float flip = 1.0e-20f;
    float lastCutoff = -1.0f, lastRes = -1.0f;
    double lastSr = -1.0;
};

} // namespace racso
