#include "dsp/WaveBank.h"

#include <algorithm>
#include <cmath>

namespace racso
{
namespace
{
struct BasicTables
{
    WaveTable saw = buildTable(sawSpectrum());
    WaveTable triangle = buildTable(triangleSpectrum());
    WaveTable sine = buildTable(sineSpectrum());
};

const BasicTables& basicTables()
{
    static const BasicTables tables; // ~3 FFT-built tables, built on first use
    return tables;
}

using Row = std::array<float, kCustomHarmonics>;

Row softSaw()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; ++n)
        r[static_cast<size_t>(n - 1)] = 1.0f / std::pow(static_cast<float>(n), 1.4f);
    return r;
}

// Odd harmonics only, with every second odd one pulled down for a hollow, woody tone.
Row hollow()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; n += 2)
        r[static_cast<size_t>(n - 1)] = (n % 4 == 1 ? 1.0f : 0.55f) / static_cast<float>(n);
    return r;
}

// Drawbar-style mix: a handful of octave and fifth partials.
Row organ()
{
    Row r{};
    r[0] = 1.00f;
    r[1] = 0.80f;
    r[2] = 0.55f;
    r[3] = 0.50f;
    r[5] = 0.35f;
    r[7] = 0.30f;
    r[9] = 0.18f;
    r[11] = 0.12f;
    return r;
}

// Sparse, uneven partials with a hole at the third harmonic.
Row bell()
{
    Row r{};
    r[0] = 1.00f;
    r[1] = 0.50f;
    r[4] = 0.55f;
    r[6] = 0.38f;
    r[10] = 0.30f;
    r[12] = 0.22f;
    r[16] = 0.16f;
    r[18] = 0.11f;
    r[22] = 0.08f;
    return r;
}

// Strong odd harmonics, whisper-weak evens.
Row reed()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; ++n)
        r[static_cast<size_t>(n - 1)] = (n % 2 == 1 ? 1.0f / std::pow(static_cast<float>(n), 0.9f)
                                                    : 0.12f / static_cast<float>(n));
    return r;
}

// Gentle rolloff plus two resonant bumps, like a sung vowel.
Row formant()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; ++n)
    {
        const float x = static_cast<float>(n);
        const float bump1 = std::exp(-0.5f * (x - 3.5f) * (x - 3.5f) / 1.2f);
        const float bump2 = std::exp(-0.5f * (x - 10.0f) * (x - 10.0f) / 3.0f);
        r[static_cast<size_t>(n - 1)] = 0.8f / x + 0.7f * bump1 + 0.4f * bump2;
    }
    return r;
}

// Energy rises toward the upper-mids then rolls off: a bright, airy pad.
Row brightPad()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; ++n)
    {
        const float x = static_cast<float>(n);
        r[static_cast<size_t>(n - 1)] = std::sqrt(x) / (1.0f + (x / 12.0f) * (x / 12.0f));
    }
    return r;
}

// Only harmonics 1, 4, 7, 10, ... (n mod 3 == 1): a metallic, comb-like colour.
Row triComb()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; n += 3)
        r[static_cast<size_t>(n - 1)] = 1.0f / std::sqrt(static_cast<float>(n));
    return r;
}
} // namespace

std::unique_ptr<CustomWaveSet> makeCustomWaveSet(const CustomWaveSet::Harmonics& harmonics)
{
    auto set = std::make_unique<CustomWaveSet>();
    set->harmonics = harmonics;
    for (size_t i = 0; i < set->tables.size(); ++i)
        set->tables[i] = buildTable(customSpectrum(harmonics[i]));
    return set;
}

WaveBank::WaveBank()
{
    (void) basicTables(); // force the shared tables to exist before any audio-thread access
    publishCustom(makeCustomWaveSet(defaultCustomHarmonics())); // custom() is never null
}

WaveBank::~WaveBank() = default;

const WaveTable& WaveBank::saw() const { return basicTables().saw; }
const WaveTable& WaveBank::triangle() const { return basicTables().triangle; }
const WaveTable& WaveBank::sine() const { return basicTables().sine; }

void WaveBank::publishCustom(std::unique_ptr<CustomWaveSet> set)
{
    if (set == nullptr)
        return;

    const std::lock_guard<std::mutex> lock(mutex_);
    custom_.store(set.get(), std::memory_order_release);
    if (current_ != nullptr)
        retired_.push_back(std::move(current_));
    current_ = std::move(set);
}

void WaveBank::collectGarbage()
{
    // Keep the newest retired set (the immediately previous publish); free the older ones.
    const std::lock_guard<std::mutex> lock(mutex_);
    if (retired_.size() > 1)
        retired_.erase(retired_.begin(), retired_.end() - 1);
}

CustomWaveSet::Harmonics WaveBank::customHarmonics() const
{
    const std::lock_guard<std::mutex> lock(mutex_);
    return current_->harmonics;
}

CustomWaveSet::Harmonics WaveBank::defaultCustomHarmonics()
{
    return {softSaw(), hollow(), organ(), bell(), reed(), formant(), brightPad(), triComb()};
}
} // namespace racso
