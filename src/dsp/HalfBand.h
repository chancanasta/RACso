#pragma once

#include <array>

namespace racso
{
// 2:1 decimator built on a polyphase IIR half-band filter: two parallel chains of first-order
// allpass sections, H(z) = 0.5 * (A0(z^2) + z^-1 A1(z^2)). Running each chain at the output
// rate on the even / (delayed) odd input samples costs 8 multiplies per output sample.
//
// Coefficients: 8-coefficient elliptic half-band (pole placement from the Jacobi-theta series
// for the half-band elliptic prototype), computed offline for a transition band of
// 0.25 +- 0.0232 of the 2x rate. At a 2x rate of 88.2 kHz (44.1 kHz host) the passband is flat
// (< 1e-6 dB ripple) to 20.0 kHz and everything above 24.1 kHz is attenuated by >= 85 dB, so
// nothing folds back into the audible band; at 96 kHz the edges are 21.8 / 26.2 kHz.
// The response is not linear phase (allpass chains), which is inaudible for a synth voice.
class HalfBandDecimator
{
public:
    void reset() noexcept;

    // Reads 2 * numOut samples from in2x and writes numOut samples to out. Any numOut >= 0;
    // the state carries over between calls, so the result is block-size independent.
    void process(const float* in2x, float* out, int numOut) noexcept;

private:
    static constexpr int kSections = 4; // per path

    struct Allpass // (a + z^-1) / (1 + a z^-1) at the output rate
    {
        float x1 = 0.0f, y1 = 0.0f;
        float run(float x, float a) noexcept
        {
            const float y = a * (x - y1) + x1;
            x1 = x;
            y1 = y;
            return y;
        }
    };

    std::array<Allpass, kSections> path0_{}, path1_{};
    float delayedOdd_ = 0.0f; // odd input sample feeding path 1 one output sample later
};
} // namespace racso
