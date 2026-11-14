#include "dsp/HalfBand.h"

namespace racso
{
namespace
{
// Ascending allpass coefficients; even indices form path 0, odd indices path 1.
// Designed offline (Python, double precision): order-17 elliptic half-band, transition
// 0.25 +- 0.0232 (fraction of the 2x rate), minimum stopband attenuation 85.0 dB.
constexpr float kPath0[4] = { 0.053662356131265077f, 0.37255923455588291f, 0.69329154475331911f, 0.89414371658435321f };
constexpr float kPath1[4] = { 0.19358800109755009f, 0.54696963722848946f, 0.80690882573302192f, 0.96592022266509825f };
} // namespace

void HalfBandDecimator::reset() noexcept
{
    path0_ = {};
    path1_ = {};
    delayedOdd_ = 0.0f;
}

void HalfBandDecimator::process(const float* in2x, float* out, int numOut) noexcept
{
    for (int i = 0; i < numOut; ++i)
    {
        float a = in2x[2 * i];
        float b = delayedOdd_;
        delayedOdd_ = in2x[2 * i + 1];
        for (int s = 0; s < kSections; ++s)
        {
            a = path0_[static_cast<size_t>(s)].run(a, kPath0[s]);
            b = path1_[static_cast<size_t>(s)].run(b, kPath1[s]);
        }
        out[i] = 0.5f * (a + b);
    }
}
} // namespace racso
