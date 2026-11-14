#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace racso::fx
{
// Values this small are treated as silence inside feedback paths (denormal guard on top of the
// hardware flush-to-zero the audio thread already sets).
inline float flushTiny(float v) noexcept
{
    return std::abs(v) < 1.0e-20f ? 0.0f : v;
}

// One-pole smoothing coefficient for a time constant (seconds) applied once per sample.
inline float onePoleCoef(double sampleRate, double tauSeconds) noexcept
{
    return static_cast<float>(1.0 - std::exp(-1.0 / (tauSeconds * sampleRate)));
}

// Same, for a step of `steps` samples between updates.
inline float onePoleCoefPerStep(double sampleRate, double tauSeconds, int steps) noexcept
{
    return static_cast<float>(1.0 - std::exp(-static_cast<double>(steps) / (tauSeconds * sampleRate)));
}

// First-order DC blocker (one-pole / one-zero high-pass): y[n] = x[n] - x[n-1] + R * y[n-1],
// R = exp(-2 pi fc / fs). At fc = 5 Hz the response is -3 dB at 5 Hz, about -0.26 dB at 20 Hz and
// under -0.04 dB from 60 Hz up, so bass fundamentals are untouched while DC (e.g. the truncated
// cycles of a hard-synced oscillator) decays with a ~32 ms time constant.
struct DcBlocker
{
    float r = 0.99935f;
    float x1 = 0.0f, y1 = 0.0f;

    void prepare(double sampleRate, double cutoffHz = 5.0) noexcept
    {
        r = static_cast<float>(std::exp(-2.0 * 3.14159265358979323846 * cutoffHz / sampleRate));
        reset();
    }
    void reset() noexcept { x1 = y1 = 0.0f; }

    // Silence stays exact: once the input has been all zeros for a whole call and the decaying
    // state is below -120 dBFS, the state snaps to 0, so the output becomes exactly 0 again (no
    // endless exponential tail after the voices stop).
    void process(float* x, int n) noexcept
    {
        float px = x1, py = y1;
        bool silent = true;
        for (int i = 0; i < n; ++i)
        {
            silent = silent && x[i] == 0.0f;
            const float y = x[i] - px + r * py;
            px = x[i];
            py = y;
            x[i] = y;
        }
        x1 = px;
        y1 = (silent && std::abs(py) < 1.0e-6f) ? 0.0f : flushTiny(py);
    }
};

// Cubic Hermite (Catmull-Rom) interpolation between y1 (t = 0) and y2 (t = 1).
inline float hermite(float y0, float y1, float y2, float y3, float t) noexcept
{
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

// One-pole smoothed parameter that can be snapped to its target (first block / after reset).
// The state is a double: in float32 the update stalls once coef * diff < ulp(cur) / 2 (a delay
// time of 12000 samples would stop 1-2 samples short, 210 samples at 192 kHz / 2 s), so the
// state must have headroom. It lands exactly on the target when within 1e-6 (mix 0 stays
// bit-transparent, no denormal tail).
struct Smoothed
{
    double cur = 0.0;

    void snap(float v) noexcept { cur = static_cast<double>(v); }

    float next(float target, float coef) noexcept
    {
        const double t = static_cast<double>(target);
        cur += static_cast<double>(coef) * (t - cur);
        if (std::abs(t - cur) < 1.0e-6)
            cur = t;
        return static_cast<float>(cur);
    }
};

// 10 ms linear crossfade between dry (g = 0) and processed (g = 1): the two gains always sum to 1
// (equal gain), so a step in the processed path is spread over 10 ms.
struct BypassFade
{
    float g = 0.0f;
    float step = 0.002f;

    void prepare(double sampleRate) noexcept { step = static_cast<float>(1.0 / (0.01 * sampleRate)); }
    void snap(bool on) noexcept { g = on ? 1.0f : 0.0f; }

    float next(bool on) noexcept
    {
        g = on ? std::min(1.0f, g + step) : std::max(0.0f, g - step);
        return g;
    }

    bool fullyOff(bool on) const noexcept { return !on && g <= 0.0f; }
};

// Power-of-two ring buffer with cubic Hermite fractional reads. read(d) returns the sample written
// d writes ago (d = 0 is the newest one); d must lie in [1, size - 3].
class DelayLine
{
public:
    void allocate(int maxDelaySamples)
    {
        int size = 8;
        while (size < maxDelaySamples + 8)
            size <<= 1;
        buf_.assign(static_cast<size_t>(size), 0.0f);
        mask_ = size - 1;
        w_ = 0;
        maxDelay_ = static_cast<float>(size - 4);
    }

    void clear() noexcept
    {
        std::fill(buf_.begin(), buf_.end(), 0.0f);
        w_ = 0;
    }

    void write(float x) noexcept
    {
        w_ = (w_ + 1) & mask_;
        buf_[static_cast<size_t>(w_)] = x;
    }

    float at(int d) const noexcept { return buf_[static_cast<size_t>((w_ - d) & mask_)]; }

    float read(float d) const noexcept
    {
        d = std::clamp(d, 1.0f, maxDelay_);
        const int i = static_cast<int>(d);
        const float t = d - static_cast<float>(i);
        return hermite(at(i - 1), at(i), at(i + 1), at(i + 2), t);
    }

    // Linear interpolation, usable down to d = 0 (pre-delay).
    float readLinear(float d) const noexcept
    {
        d = std::clamp(d, 0.0f, maxDelay_);
        const int i = static_cast<int>(d);
        const float t = d - static_cast<float>(i);
        const float a = at(i), b = at(i + 1);
        return a + t * (b - a);
    }

private:
    std::vector<float> buf_;
    int mask_ = 7;
    int w_ = 0;
    float maxDelay_ = 4.0f;
};

// Peak envelope follower: 10 ms attack, 250 ms release (one-pole time constants) on
// max(|L|, |R|). process() returns the envelope at the end of the block.
class EnvelopeFollower
{
public:
    void prepare(double sampleRate) noexcept
    {
        attack_ = static_cast<float>(std::exp(-1.0 / (0.010 * sampleRate)));
        release_ = static_cast<float>(std::exp(-1.0 / (0.250 * sampleRate)));
        env_ = 0.0f;
    }

    void reset() noexcept { env_ = 0.0f; }

    float process(const float* L, const float* R, int n) noexcept
    {
        float e = env_;
        for (int i = 0; i < n; ++i)
        {
            const float a = std::max(std::abs(L[i]), std::abs(R[i]));
            const float c = a > e ? attack_ : release_;
            e = a + c * (e - a);
        }
        env_ = e < 1.0e-12f ? 0.0f : e;
        return env_;
    }

private:
    float attack_ = 0.998f, release_ = 0.9999f;
    float env_ = 0.0f;
};
} // namespace racso::fx
