#pragma once

#include <array>
#include <vector>

namespace racso
{
constexpr int kTableSize = 2048;
constexpr int kNumMips = 10;
constexpr int kCustomHarmonics = 32;

// Highest harmonic a table can hold. Harmonic 1024 would sit exactly on Nyquist of a
// 2048-sample table, so it is dropped: mip m keeps harmonics 1..min(1023, 1024 >> m).
constexpr int kMaxHarmonic = kTableSize / 2 - 1;

constexpr int harmonicLimitForMip(int mip) noexcept
{
    const int nominal = (kTableSize / 2) >> mip;
    return nominal < kMaxHarmonic ? nominal : kMaxHarmonic;
}

// Sine-phase amplitude of harmonic n at index n-1: x(t) = sum_n a[n-1] * sin(2*pi*n*t).
using Spectrum = std::vector<float>;

// Result of mip selection for one phase increment; compute once per block/voice and reuse
// it with the read() overload below to avoid a log2 per sample.
struct MipBlend
{
    int lo = 0;       // mip index of the more detailed table
    float frac = 0.f; // weight of mip lo + 1 (0 = pure lo)
};

struct WaveTable
{
    // mip[m] holds one cycle (kTableSize samples) plus a guard sample equal to sample 0.
    std::array<std::array<float, kTableSize + 1>, kNumMips> mip{};

    // Chooses the mips for phaseInc (cycles per sample = frequency / sampleRate).
    //
    // Let maxHarm = 0.5 / phaseInc be the highest harmonic that stays below Nyquist and
    // pos = log2(1024 / maxHarm). Mip m is alias-free iff its limit (1024 >> m) <= maxHarm,
    // i.e. m >= pos. To fade between mips without ever mixing in an aliasing one, the blend
    // runs between mips floor(pos) + 1 and floor(pos) + 2 (both alias-free), weighted by
    // frac(pos). The result is continuous in phaseInc and clamped to mips 0..kNumMips-1;
    // phaseInc <= 0 (or NaN) selects mip 0.
    static MipBlend selectMip(double phaseInc) noexcept;

    // phase01 in [0, 1]; linear interpolation in-table. No allocation.
    float read(double phase01, const MipBlend& blend) const noexcept;
    float read(double phase01, double phaseInc) const noexcept { return read(phase01, selectMip(phaseInc)); }
};

// Builds all kNumMips mips from the spectrum with an inverse real FFT. The peak of mip 0 is
// normalised to 1.0 and the same gain is applied to every mip, so level does not step
// between mips. An all-zero spectrum yields a silent table. Offline (allocates): the scratch is on
// the heap, but the returned WaveTable (~80 KB) is a stack temporary at most call sites, so code
// that may run on a thread with a small stack fills tables in place with buildTableInto().
WaveTable buildTable(const Spectrum& spectrum);
// As buildTable(), writing into an existing table (no large stack use; safe on worker threads).
void buildTableInto(const Spectrum& spectrum, WaveTable& table);

// Falling saw (amplitude 1/n), triangle (odd n, alternating sign, 1/n^2) and sine.
Spectrum sawSpectrum();
Spectrum triangleSpectrum();
Spectrum sineSpectrum();
Spectrum customSpectrum(const std::array<float, kCustomHarmonics>& harmonics);
} // namespace racso
