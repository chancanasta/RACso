#include "dsp/WaveBank.h"

#include <algorithm>
#include <cmath>

#include "dsp/FloatChecks.h"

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

// The recipes are evaluated in double precision and rounded to float once: std::pow / std::exp in
// float differ in the last bit between compiler settings (Debug vs Release, /fp:fast), which would
// make the defaults differ from the values stored in Init.racso. In double the chance that two
// builds round to different floats is negligible.
constexpr double dbl(int n) { return static_cast<double>(n); }

Row softSaw()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; ++n)
        r[static_cast<size_t>(n - 1)] = static_cast<float>(1.0 / std::pow(dbl(n), 1.4));
    return r;
}

// Odd harmonics only, with every second odd one pulled down for a hollow, woody tone.
Row hollow()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; n += 2)
        r[static_cast<size_t>(n - 1)] = static_cast<float>((n % 4 == 1 ? 1.0 : 0.55) / dbl(n));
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
        r[static_cast<size_t>(n - 1)] = static_cast<float>(n % 2 == 1 ? 1.0 / std::pow(dbl(n), 0.9) : 0.12 / dbl(n));
    return r;
}

// Gentle rolloff plus two resonant bumps, like a sung vowel.
Row formant()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; ++n)
    {
        const double x = dbl(n);
        const double bump1 = std::exp(-0.5 * (x - 3.5) * (x - 3.5) / 1.2);
        const double bump2 = std::exp(-0.5 * (x - 10.0) * (x - 10.0) / 3.0);
        r[static_cast<size_t>(n - 1)] = static_cast<float>(0.8 / x + 0.7 * bump1 + 0.4 * bump2);
    }
    return r;
}

// Energy rises toward the upper-mids then rolls off: a bright, airy pad.
Row brightPad()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; ++n)
    {
        const double x = dbl(n);
        r[static_cast<size_t>(n - 1)] = static_cast<float>(std::sqrt(x) / (1.0 + (x / 12.0) * (x / 12.0)));
    }
    return r;
}

// Only harmonics 1, 4, 7, 10, ... (n mod 3 == 1): a metallic, comb-like colour.
Row triComb()
{
    Row r{};
    for (int n = 1; n <= kCustomHarmonics; n += 3)
        r[static_cast<size_t>(n - 1)] = static_cast<float>(1.0 / std::sqrt(dbl(n)));
    return r;
}
// Scales a non-zero recipe so its peak is exactly 1.
Row peakOne(Row r)
{
    float peak = 0.0f;
    for (const float v : r)
        peak = std::max(peak, v);
    if (peak > 0.0f)
        for (auto& v : r)
            v = v == peak ? 1.0f : std::min(1.0f, static_cast<float>(static_cast<double>(v) / static_cast<double>(peak)));
    return r;
}
} // namespace

void limitHarmonicPeak(std::array<float, kCustomHarmonics>& harmonics) noexcept
{
    float peak = 0.0f;
    for (auto& v : harmonics)
    {
        if (!isFiniteBits(v) || v < 0.0f)
            v = 0.0f;
        peak = std::max(peak, v);
    }
    if (peak <= 1.0f)
        return;
    for (auto& v : harmonics)
        v = v == peak ? 1.0f : std::min(1.0f, v / peak);
}

std::unique_ptr<CustomWaveSet> makeCustomWaveSet(const CustomWaveSet::Harmonics& harmonics)
{
    auto set = std::make_unique<CustomWaveSet>();
    set->harmonics = harmonics;
    for (size_t i = 0; i < set->tables.size(); ++i)
        buildTableInto(customSpectrum(harmonics[i]), set->tables[i]); // in place: no 80 KB stack temporaries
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

CustomWaveSet* WaveBank::adopt(std::unique_ptr<CustomWaveSet> set)
{
    set->generation = ++nextGeneration_;
    auto* raw = set.get();
    owned_.push_back(Owned{ std::move(set) });
    return raw;
}

void WaveBank::advanceLive(std::atomic<const CustomWaveSet*>& live, const CustomWaveSet* set) noexcept
{
    // Only ever move to a newer generation. `cur` may be dereferenced: it is reachable, and the
    // caller is either inside an audio block or holds the mutex, so it cannot be freed meanwhile.
    const CustomWaveSet* cur = live.load(std::memory_order_seq_cst);
    while ((cur == nullptr || set->generation > cur->generation)
           && !live.compare_exchange_weak(cur, set, std::memory_order_seq_cst))
    {
    }
}

void WaveBank::publishCustom(std::unique_ptr<CustomWaveSet> set)
{
    if (set == nullptr)
        return;

    const std::lock_guard<std::mutex> lock(mutex_);
    publishLocked(std::move(set));
}

uint64_t WaveBank::publishCustomIfNewest(std::unique_ptr<CustomWaveSet> set, uint64_t expectedNewest)
{
    if (set == nullptr)
        return 0;

    const std::lock_guard<std::mutex> lock(mutex_);
    if (nextGeneration_ != expectedNewest)
        return 0; // something newer was published or staged meanwhile: it wins
    return publishLocked(std::move(set))->generation;
}

CustomWaveSet* WaveBank::publishLocked(std::unique_ptr<CustomWaveSet> set)
{
    auto* raw = adopt(std::move(set));
    // A staged set is older by construction: drop it. If the audio thread grabs it first, it
    // loses the generation compare-exchange in advanceLive and is discarded there.
    const CustomWaveSet* staged = pending_.load(std::memory_order_seq_cst);
    if (staged != nullptr)
        pending_.compare_exchange_strong(staged, nullptr, std::memory_order_seq_cst);
    advanceLive(custom_, raw);
    return raw;
}

void WaveBank::stageCustom(std::unique_ptr<CustomWaveSet> set)
{
    if (set == nullptr)
        return;

    const std::lock_guard<std::mutex> lock(mutex_);
    pending_.store(adopt(std::move(set)), std::memory_order_seq_cst);
}

bool WaveBank::commitPending(const std::atomic<bool>* veto) noexcept
{
    // The set stays in pending_ until it is in custom_, so it is always in at least one atomic.
    const CustomWaveSet* staged = pending_.load(std::memory_order_seq_cst);
    if (staged == nullptr)
        return false;
    // Checked after loading `staged`: whoever staged it raised the veto (patch fade) first, so a
    // set staged together with a fade request is never committed before that fade.
    if (veto != nullptr && veto->load(std::memory_order_seq_cst))
        return false;
    advanceLive(custom_, staged); // fails harmlessly if a newer set was published meanwhile
    pending_.compare_exchange_strong(staged, nullptr, std::memory_order_seq_cst);
    return custom_.load(std::memory_order_seq_cst) == staged;
}

// Correctness argument. The audio thread only touches custom_ / pending_ and only holds set
// pointers in locals between beginAudioBlock() and endAudioBlock(); every other writer of the two
// atomics holds mutex_, which is held here too. The counter is read before (s0) and after (s1) the
// two atomic loads. If s0 == s1 and it is even, no audio block was in flight at any moment of
// that window: the atomics did not change during it (so the two loads form an exact snapshot) and
// no audio local held any set. A set in neither atomic at that point is therefore unreachable for
// good: later blocks take pointers only from the atomics, and nobody stores an old pointer back
// (publish / stage only store new sets, the audio thread only moves pending_ into custom_). Any
// other window (a block was or became in flight) frees nothing, because a block may hold a set
// out of the atomics, e.g. one it read from pending_ just before a stage replaced it, and could
// still make it live. Such sets are freed by a later collectGarbage() that hits a quiet window
// (the processor's timer calls it at 30 Hz; blocks are short, so gaps between them are common).
void WaveBank::collectGarbage()
{
    const std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t s0 = audioSeq_.load(std::memory_order_seq_cst);
    const CustomWaveSet* staged = pending_.load(std::memory_order_seq_cst);
    if (betweenLoadsHook_)
        betweenLoadsHook_(); // tests only (WaveBankTestAccess): simulate audio work in the window
    const CustomWaveSet* live = custom_.load(std::memory_order_seq_cst);
    const uint64_t s1 = audioSeq_.load(std::memory_order_seq_cst);
    if (s0 != s1 || (s1 & 1u) != 0u)
        return;

    owned_.erase(std::remove_if(owned_.begin(), owned_.end(),
                                [&](const Owned& o) { return o.set.get() != live && o.set.get() != staged; }),
                 owned_.end());
}

CustomWaveSet::Harmonics WaveBank::customHarmonics() const { return customHarmonics(nullptr); }

CustomWaveSet::Harmonics WaveBank::customHarmonics(uint64_t* newestGeneration) const
{
    const std::lock_guard<std::mutex> lock(mutex_);
    if (newestGeneration != nullptr)
        *newestGeneration = nextGeneration_; // the newest set always stays owned (it is in an atomic)
    const CustomWaveSet* newest = nullptr;
    for (const auto& o : owned_)
        if (newest == nullptr || o.set->generation > newest->generation)
            newest = o.set.get();
    return newest != nullptr ? newest->harmonics : defaultCustomHarmonics();
}

int WaveBank::ownedSetCount() const
{
    const std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<int>(owned_.size());
}

CustomWaveSet::Harmonics WaveBank::defaultCustomHarmonics()
{
    return {peakOne(softSaw()), peakOne(hollow()),  peakOne(organ()),     peakOne(bell()),
            peakOne(reed()),    peakOne(formant()), peakOne(brightPad()), peakOne(triComb())};
}
} // namespace racso
