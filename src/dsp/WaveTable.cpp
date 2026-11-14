#include "dsp/WaveTable.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <numbers>

namespace racso
{
namespace
{
using Complex = std::complex<double>;

// In-place iterative radix-2 FFT with e^{+i...} twiddles (inverse transform, unscaled).
void inverseFft(std::array<Complex, kTableSize>& data)
{
    // Bit-reversal permutation.
    for (int i = 1, j = 0; i < kTableSize; ++i)
    {
        int bit = kTableSize >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(data[static_cast<size_t>(i)], data[static_cast<size_t>(j)]);
    }

    for (int len = 2; len <= kTableSize; len <<= 1)
    {
        const double angle = 2.0 * std::numbers::pi / len;
        const Complex wLen(std::cos(angle), std::sin(angle));
        for (int i = 0; i < kTableSize; i += len)
        {
            Complex w(1.0, 0.0);
            for (int k = 0; k < len / 2; ++k)
            {
                const auto a = static_cast<size_t>(i + k);
                const auto b = static_cast<size_t>(i + k + len / 2);
                const Complex u = data[a];
                const Complex v = data[b] * w;
                data[a] = u + v;
                data[b] = u - v;
                w *= wLen;
            }
        }
    }
}

// One mip in double precision: harmonics 1..limit of the spectrum, sine phase.
// x[t] = sum a_n sin(2 pi n t / N)  <=>  X[n] = -i a_n / 2, X[N-n] = conj(X[n]).
// `bins` is caller-provided scratch (heap: 32 KB is too much to put on a worker thread's stack).
void renderMip(const Spectrum& spectrum, int limit, std::array<Complex, kTableSize>& bins, std::array<double, kTableSize>& out)
{
    bins.fill(Complex {});
    const int count = std::min(limit, static_cast<int>(spectrum.size()));
    for (int n = 1; n <= count; ++n)
    {
        const double a = spectrum[static_cast<size_t>(n - 1)];
        bins[static_cast<size_t>(n)] = Complex(0.0, -0.5 * a);
        bins[static_cast<size_t>(kTableSize - n)] = Complex(0.0, 0.5 * a);
    }

    inverseFft(bins);
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = bins[i].real();
}

// Scratch for one build (~200 KB), heap-allocated so building is safe on any thread's stack.
struct BuildScratch
{
    std::array<Complex, kTableSize> bins {};
    std::array<std::array<double, kTableSize>, kNumMips> rendered {};
};
} // namespace

MipBlend WaveTable::selectMip(double phaseInc) noexcept
{
    MipBlend blend;
    if (!(phaseInc > 0.0)) // also catches NaN
        return blend;

    // pos = log2(1024 / maxHarm) = log2(2048 * phaseInc); shift by one mip so both blended
    // mips stay alias-free (see header).
    const double q = std::clamp(std::log2(static_cast<double>(kTableSize) * phaseInc) + 1.0, 0.0,
                                static_cast<double>(kNumMips - 1));
    const double lo = std::floor(q);
    blend.lo = static_cast<int>(lo);
    blend.frac = blend.lo >= kNumMips - 1 ? 0.f : static_cast<float>(q - lo);
    return blend;
}

float WaveTable::read(double phase01, const MipBlend& blend) const noexcept
{
    const double scaled = phase01 * kTableSize;
    int index = static_cast<int>(scaled);
    index = std::clamp(index, 0, kTableSize - 1);
    const auto f = static_cast<float>(scaled - index);

    const auto& a = mip[static_cast<size_t>(blend.lo)];
    const float va = a[static_cast<size_t>(index)] + f * (a[static_cast<size_t>(index) + 1] - a[static_cast<size_t>(index)]);
    if (blend.frac <= 0.f)
        return va;

    const auto& b = mip[static_cast<size_t>(blend.lo) + 1];
    const float vb = b[static_cast<size_t>(index)] + f * (b[static_cast<size_t>(index) + 1] - b[static_cast<size_t>(index)]);
    return va + blend.frac * (vb - va);
}

void buildTableInto(const Spectrum& spectrum, WaveTable& table)
{
    const auto scratch = std::make_unique<BuildScratch>();
    auto& rendered = scratch->rendered;
    for (int m = 0; m < kNumMips; ++m)
        renderMip(spectrum, harmonicLimitForMip(m), scratch->bins, rendered[static_cast<size_t>(m)]);

    double peak = 0.0;
    for (const double v : rendered[0])
        peak = std::max(peak, std::abs(v));
    const double gain = peak > 1e-12 ? 1.0 / peak : 0.0;

    for (size_t m = 0; m < static_cast<size_t>(kNumMips); ++m)
    {
        for (size_t i = 0; i < static_cast<size_t>(kTableSize); ++i)
            table.mip[m][i] = static_cast<float>(rendered[m][i] * gain);
        table.mip[m][kTableSize] = table.mip[m][0];
    }
}

WaveTable buildTable(const Spectrum& spectrum)
{
    WaveTable table;
    buildTableInto(spectrum, table);
    return table;
}

Spectrum sawSpectrum()
{
    Spectrum s(static_cast<size_t>(kMaxHarmonic));
    for (int n = 1; n <= kMaxHarmonic; ++n)
        s[static_cast<size_t>(n - 1)] = 1.0f / static_cast<float>(n);
    return s;
}

Spectrum triangleSpectrum()
{
    Spectrum s(static_cast<size_t>(kMaxHarmonic), 0.0f);
    for (int n = 1; n <= kMaxHarmonic; n += 2)
    {
        const float sign = ((n - 1) / 2) % 2 == 0 ? 1.0f : -1.0f;
        s[static_cast<size_t>(n - 1)] = sign / static_cast<float>(n * n);
    }
    return s;
}

Spectrum sineSpectrum()
{
    return Spectrum{1.0f};
}

Spectrum customSpectrum(const std::array<float, kCustomHarmonics>& harmonics)
{
    return Spectrum(harmonics.begin(), harmonics.end());
}
} // namespace racso
