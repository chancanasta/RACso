#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <functional>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <vector>

#include "dsp/WaveBank.h"
#include "dsp/WaveTable.h"

using namespace racso;

namespace
{
// Naive DFT power for bins 0..numBins-1 (test-only, O(n * numBins)).
std::vector<double> dftPower(const float* x, int n, int numBins)
{
    std::vector<double> c(static_cast<size_t>(n)), s(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
    {
        c[static_cast<size_t>(i)] = std::cos(2.0 * std::numbers::pi * i / n);
        s[static_cast<size_t>(i)] = std::sin(2.0 * std::numbers::pi * i / n);
    }

    std::vector<double> power(static_cast<size_t>(numBins));
    for (int k = 0; k < numBins; ++k)
    {
        double re = 0.0, im = 0.0;
        for (int t = 0; t < n; ++t)
        {
            const auto idx = static_cast<size_t>((static_cast<long long>(k) * t) % n);
            re += x[t] * c[idx];
            im -= x[t] * s[idx];
        }
        power[static_cast<size_t>(k)] = re * re + im * im;
    }
    return power;
}

double peakAbs(const std::array<float, kTableSize + 1>& table)
{
    double p = 0.0;
    for (const float v : table)
        p = std::max(p, static_cast<double>(std::abs(v)));
    return p;
}

// Renders 4096 samples of a saw whose fundamental sits exactly on FFT bin `fundBin`
// (phaseInc = fundBin / 4096 cycles per sample, so the window holds whole cycles) and returns
// the worst non-harmonic bin in dB relative to the fundamental. Folded aliases land on bins
// that are not multiples of fundBin, so they cannot hide under a harmonic.
double worstNonHarmonicDb(const WaveTable& table, int fundBin)
{
    constexpr int kN = 4096;
    const double phaseInc = static_cast<double>(fundBin) / kN;

    std::vector<float> out(kN);
    double phase = 0.0;
    for (int i = 0; i < kN; ++i)
    {
        out[static_cast<size_t>(i)] = table.read(phase, phaseInc);
        phase += phaseInc;
        phase -= std::floor(phase);
    }

    const auto power = dftPower(out.data(), kN, kN / 2 + 1);
    double worst = 0.0;
    for (int k = 1; k < static_cast<int>(power.size()); ++k)
        if (k % fundBin != 0)
            worst = std::max(worst, power[static_cast<size_t>(k)]);
    return 10.0 * std::log10(worst / power[static_cast<size_t>(fundBin)]);
}
} // namespace

TEST_CASE("mip m contains no harmonics above its limit", "[wavetable]")
{
    const WaveTable saw = buildTable(sawSpectrum());

    for (int m = 0; m < kNumMips; ++m)
    {
        const int limit = 1024 >> m;
        const auto power = dftPower(saw.mip[static_cast<size_t>(m)].data(), kTableSize, kTableSize / 2 + 1);

        double total = 0.0, above = 0.0;
        for (size_t k = 0; k < power.size(); ++k)
        {
            total += power[k];
            if (static_cast<int>(k) > limit)
                above += power[k];
        }

        INFO("mip " << m << " limit " << limit);
        REQUIRE(total > 0.0);
        REQUIRE(above / total < 1e-6);

        // The limit is really used: the top permitted harmonic is present
        // (harmonic 1024 is dropped from mip 0, whose top is 1023).
        const auto top = static_cast<size_t>(std::min(limit, kMaxHarmonic));
        REQUIRE(power[top] > 0.0);
        REQUIRE(power[top] / power[1] > 0.5 / (static_cast<double>(top) * static_cast<double>(top)));
    }
}

TEST_CASE("read selects alias-free mip", "[wavetable]")
{
    const WaveTable saw = buildTable(sawSpectrum());

    // bin 43 of 4096 at 96 kHz is ~1008 Hz (oversampled engine rate); bin 410 is ~9.6 kHz.
    for (const int bin : {43, 120, 410})
    {
        const double db = worstNonHarmonicDb(saw, bin);
        INFO("fundamental bin " << bin << ": worst non-harmonic bin " << db << " dB");
        REQUIRE(db < -80.0);
    }
}

TEST_CASE("mip selection clamps and is continuous", "[wavetable]")
{
    // Very low notes use the most detailed mip, very high notes the least detailed.
    REQUIRE(WaveTable::selectMip(1e-6).lo == 0);
    REQUIRE(WaveTable::selectMip(1e-6).frac == 0.0f);
    REQUIRE(WaveTable::selectMip(0.0).lo == 0);
    REQUIRE(WaveTable::selectMip(0.49).lo == kNumMips - 1);
    REQUIRE(WaveTable::selectMip(0.49).frac == 0.0f);

    // Both blended mips (lo and lo + 1) are alias-free once the clamp does not bind:
    // their harmonic limit is <= maxHarm = 0.5 / phaseInc.
    for (double inc = 1.0 / 2048.0; inc < 0.125; inc *= 1.013)
    {
        const MipBlend b = WaveTable::selectMip(inc);
        const double maxHarm = 0.5 / inc;
        INFO("phaseInc " << inc << " lo " << b.lo << " frac " << b.frac);
        REQUIRE(static_cast<double>(1024 >> b.lo) <= maxHarm);
        if (b.frac > 0.f)
            REQUIRE(static_cast<double>(1024 >> (b.lo + 1)) <= maxHarm);
    }

    // Continuity: the blended read barely moves for tiny phaseInc changes.
    const WaveTable saw = buildTable(sawSpectrum());
    double worstJump = 0.0;
    for (double inc = 0.002; inc < 0.2; inc *= 1.0005)
        worstJump = std::max(worstJump, static_cast<double>(std::abs(saw.read(0.3, inc) - saw.read(0.3, inc * 1.0005))));
    REQUIRE(worstJump < 0.05);
}

TEST_CASE("read is exact at table points and guards the end", "[wavetable]")
{
    const WaveTable sine = buildTable(sineSpectrum());
    REQUIRE(std::abs(sine.read(0.0, 1e-6)) < 1e-6f);
    REQUIRE(std::abs(sine.read(0.25, 1e-6) - 1.0f) < 1e-4f);
    REQUIRE(std::abs(sine.read(1.0, 1e-6)) < 1e-4f); // phase exactly 1.0 stays in bounds
}

TEST_CASE("tables are normalised", "[wavetable]")
{
    WaveBank bank;

    auto check = [](const WaveTable& t, const char* name)
    {
        INFO(name);
        const double p = peakAbs(t.mip[0]);
        REQUIRE(p >= 0.99);
        REQUIRE(p <= 1.0);
        for (const auto& mip : t.mip)
            REQUIRE(mip[kTableSize] == mip[0]); // guard sample
    };

    check(bank.saw(), "saw");
    check(bank.triangle(), "triangle");
    check(bank.sine(), "sine");

    const auto defaults = WaveBank::defaultCustomHarmonics();
    for (const auto& recipe : defaults)
        check(buildTable(customSpectrum(recipe)), "custom default");
}

TEST_CASE("one gain is shared by all mips of a table", "[wavetable]")
{
    // A sine spectrum has no harmonics to lose, so every mip must have the same peak; a
    // per-mip normalisation would also pass this, so also check the saw's fundamental level.
    const WaveTable sine = buildTable(sineSpectrum());
    for (const auto& mip : sine.mip)
        REQUIRE(std::abs(peakAbs(mip) - peakAbs(sine.mip[0])) < 1e-5);

    const WaveTable saw = buildTable(sawSpectrum());
    const auto p0 = dftPower(saw.mip[0].data(), kTableSize, 2);
    const auto p9 = dftPower(saw.mip[9].data(), kTableSize, 2);
    REQUIRE(std::abs(p0[1] / p9[1] - 1.0) < 1e-4); // identical fundamental => identical gain
}

TEST_CASE("default custom harmonics are distinct and non-silent", "[wavetable]")
{
    const auto defaults = WaveBank::defaultCustomHarmonics();
    for (size_t i = 0; i < defaults.size(); ++i)
    {
        REQUIRE(*std::max_element(defaults[i].begin(), defaults[i].end()) > 0.0f);
        for (size_t j = i + 1; j < defaults.size(); ++j)
            REQUIRE(defaults[i] != defaults[j]);
    }
}

// Retirement contract (Task 12 fix): a set is freed once it is unreachable (neither live nor
// staged) and no audio block that could have taken it is still in flight. The old "survives one
// further publish" rule was time-based and unsafe for several publishes inside one block.
TEST_CASE("publishCustom swaps atomically; retired sets wait for the in-flight block", "[wavetable]")
{
    const int baseline = CustomWaveSet::liveCount();
    WaveBank bank;
    REQUIRE(bank.custom() != nullptr);
    REQUIRE(CustomWaveSet::liveCount() == baseline + 1);

    const auto defaults = WaveBank::defaultCustomHarmonics();
    auto makeSet = [&](float marker)
    {
        auto h = defaults;
        h[0][0] = marker;
        return makeCustomWaveSet(h);
    };

    bank.beginAudioBlock(); // an audio block is running and grabs the live set
    bank.publishCustom(makeSet(0.25f)); // A
    const CustomWaveSet* a = bank.custom();
    REQUIRE(a->harmonics[0][0] == 0.25f);

    bank.publishCustom(makeSet(0.5f)); // B
    const CustomWaveSet* b = bank.custom();
    REQUIRE(b != a);
    REQUIRE(b->harmonics[0][0] == 0.5f);
    bank.publishCustom(makeSet(0.75f)); // C
    REQUIRE(bank.custom()->harmonics[0][0] == 0.75f);
    REQUIRE(CustomWaveSet::liveCount() == baseline + 4); // nothing freed before collectGarbage

    bank.collectGarbage();
    REQUIRE(CustomWaveSet::liveCount() == baseline + 4); // the block in flight may hold any of them
    REQUIRE(a->harmonics[0][0] == 0.25f);
    REQUIRE(b->harmonics[0][0] == 0.5f);
    bank.collectGarbage();
    REQUIRE(CustomWaveSet::liveCount() == baseline + 4); // still the same block

    bank.endAudioBlock();
    bank.collectGarbage();
    REQUIRE(CustomWaveSet::liveCount() == baseline + 1); // only C (live) remains
    REQUIRE(bank.ownedSetCount() == 1);

    bank.collectGarbage(); // idempotent
    REQUIRE(CustomWaveSet::liveCount() == baseline + 1);

    // No block in flight: an unreachable set is freed by the next collectGarbage().
    bank.publishCustom(makeSet(0.125f));
    bank.collectGarbage();
    REQUIRE(CustomWaveSet::liveCount() == baseline + 1);
    REQUIRE(bank.custom()->harmonics[0][0] == 0.125f);
}

TEST_CASE("sets unreachable during a block are freed only by a GC outside any block", "[wavetable]")
{
    const int baseline = CustomWaveSet::liveCount();
    WaveBank bank;
    bank.beginAudioBlock();
    const CustomWaveSet* old = bank.custom();
    bank.publishCustom(makeCustomWaveSet(WaveBank::defaultCustomHarmonics()));
    bank.collectGarbage(); // block N in flight: nothing freed
    REQUIRE(CustomWaveSet::liveCount() == baseline + 2);
    REQUIRE(old->tables[0].mip[0][0] == old->tables[0].mip[0][0]); // still readable
    bank.endAudioBlock();
    bank.beginAudioBlock(); // block N+1 in flight: still nothing freed (no quiet window)
    bank.collectGarbage();
    REQUIRE(CustomWaveSet::liveCount() == baseline + 2);
    bank.endAudioBlock();
    bank.collectGarbage(); // quiet window
    REQUIRE(CustomWaveSet::liveCount() == baseline + 1);
}

namespace
{
auto markedSet(float marker)
{
    auto h = WaveBank::defaultCustomHarmonics();
    h[1][1] = marker;
    return makeCustomWaveSet(h);
}
} // namespace

TEST_CASE("staged sets go live only on commit, newest generation wins", "[wavetable]")
{
    const int baseline = CustomWaveSet::liveCount();
    WaveBank bank;
    const CustomWaveSet* initial = bank.custom();

    bank.stageCustom(markedSet(0.1f));
    REQUIRE(bank.custom() == initial); // not live yet
    REQUIRE(bank.hasPending());
    REQUIRE(bank.customHarmonics()[1][1] == 0.1f); // reports the newest recipe

    bank.stageCustom(markedSet(0.2f)); // supersedes the first staged set
    bank.collectGarbage();
    REQUIRE(CustomWaveSet::liveCount() == baseline + 2); // initial + second staged

    // A raised veto (patch fade pending) blocks the commit.
    std::atomic<bool> veto { true };
    bank.beginAudioBlock();
    REQUIRE_FALSE(bank.commitPending(&veto));
    REQUIRE(bank.custom() == initial);
    veto = false;
    REQUIRE(bank.commitPending(&veto));
    REQUIRE(bank.custom()->harmonics[1][1] == 0.2f);
    REQUIRE_FALSE(bank.hasPending());
    REQUIRE_FALSE(bank.commitPending());
    bank.endAudioBlock();
    bank.collectGarbage();
    REQUIRE(CustomWaveSet::liveCount() == baseline + 1);

    // A publish drops an older staged set; it can never go live afterwards.
    bank.stageCustom(markedSet(0.5f));
    bank.publishCustom(markedSet(0.6f));
    REQUIRE_FALSE(bank.hasPending());
    bank.beginAudioBlock();
    REQUIRE_FALSE(bank.commitPending());
    bank.endAudioBlock();
    REQUIRE(bank.custom()->harmonics[1][1] == 0.6f);
    bank.collectGarbage();
    REQUIRE(CustomWaveSet::liveCount() == baseline + 1);
}

namespace racso
{
// Test-only access: runs a callback between collectGarbage()'s two atomic loads, i.e. inside the
// window in which the message thread may be preempted while the audio thread keeps running.
struct WaveBankTestAccess
{
    static void setBetweenLoadsHook(WaveBank& bank, std::function<void()> hook)
    {
        bank.betweenLoadsHook_ = std::move(hook);
    }
};
} // namespace racso

TEST_CASE("GC race: a full audio block commits a staged set inside the snapshot window", "[wavetable]")
{
    const int baseline = CustomWaveSet::liveCount();
    WaveBank bank;
    const CustomWaveSet* initial = bank.custom();
    bank.stageCustom(markedSet(0.3f));
    REQUIRE(CustomWaveSet::liveCount() == baseline + 2);

    const CustomWaveSet* committed = nullptr;
    WaveBankTestAccess::setBetweenLoadsHook(bank, [&] {
        bank.beginAudioBlock(); // audio thread: block starts,
        REQUIRE(bank.commitPending()); // moves the staged set from pending_ to custom_,
        committed = bank.custom();
        bank.endAudioBlock(); // and ends before the GC's second load
    });
    bank.collectGarbage();
    WaveBankTestAccess::setBetweenLoadsHook(bank, {});

    REQUIRE(committed != nullptr);
    REQUIRE(bank.custom() == committed);
    REQUIRE(CustomWaveSet::liveCount() == baseline + 2); // the live set must not have been freed
    REQUIRE(bank.ownedSetCount() == 2);
    REQUIRE(committed->harmonics[1][1] == 0.3f);

    bank.collectGarbage(); // quiet window: only the replaced initial set goes
    REQUIRE(CustomWaveSet::liveCount() == baseline + 1);
    REQUIRE(bank.custom() == committed);
    REQUIRE(bank.custom() != initial);
    REQUIRE(committed->harmonics[1][1] == 0.3f);
}

TEST_CASE("GC race: a block that starts inside the snapshot window keeps its sets", "[wavetable]")
{
    const int baseline = CustomWaveSet::liveCount();
    WaveBank bank;
    bank.publishCustom(markedSet(0.4f)); // the constructor's set is now unreachable
    bank.stageCustom(markedSet(0.45f));
    REQUIRE(CustomWaveSet::liveCount() == baseline + 3);

    const CustomWaveSet* held = nullptr;
    WaveBankTestAccess::setBetweenLoadsHook(bank, [&] {
        bank.beginAudioBlock(); // block starts and is still running when the GC finishes
        held = bank.custom();
        REQUIRE(bank.commitPending()); // replaces the set it holds; it must survive this block
    });
    bank.collectGarbage();
    WaveBankTestAccess::setBetweenLoadsHook(bank, {});
    REQUIRE(CustomWaveSet::liveCount() == baseline + 3); // nothing freed
    REQUIRE(held->harmonics[1][1] == 0.4f);

    bank.collectGarbage(); // block still in flight: nothing freed
    REQUIRE(CustomWaveSet::liveCount() == baseline + 3);
    REQUIRE(held->harmonics[1][1] == 0.4f);
    bank.endAudioBlock();

    bank.collectGarbage();
    REQUIRE(CustomWaveSet::liveCount() == baseline + 1);
    REQUIRE(bank.custom()->harmonics[1][1] == 0.45f);
}

TEST_CASE("GC race: a block running across the whole window keeps everything", "[wavetable]")
{
    const int baseline = CustomWaveSet::liveCount();
    WaveBank bank;
    bank.stageCustom(markedSet(0.7f));
    bank.beginAudioBlock(); // block N runs through the entire GC
    WaveBankTestAccess::setBetweenLoadsHook(bank, [&] { REQUIRE(bank.commitPending()); });
    bank.collectGarbage();
    WaveBankTestAccess::setBetweenLoadsHook(bank, {});
    REQUIRE(CustomWaveSet::liveCount() == baseline + 2);
    bank.endAudioBlock();
    bank.collectGarbage();
    REQUIRE(CustomWaveSet::liveCount() == baseline + 1);
    REQUIRE(bank.custom()->harmonics[1][1] == 0.7f);
}

TEST_CASE("WaveBank destroys its custom sets", "[wavetable]")
{
    const int baseline = CustomWaveSet::liveCount();
    {
        WaveBank bank;
        bank.publishCustom(makeCustomWaveSet(WaveBank::defaultCustomHarmonics()));
        bank.publishCustom(makeCustomWaveSet(WaveBank::defaultCustomHarmonics()));
        REQUIRE(CustomWaveSet::liveCount() == baseline + 3); // constructor's set + two publishes
    }
    REQUIRE(CustomWaveSet::liveCount() == baseline);
}

// Run in Release with: racso_tests "[!benchmark]". Measures WaveBank start-up cost: the three
// basic tables (built once per process on first WaveBank construction) plus a full custom set.
TEST_CASE("WaveBank build time", "[!benchmark][wavetable]")
{
    using clock = std::chrono::steady_clock;
    auto ms = [](clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };

    const auto t0 = clock::now();
    WaveBank bank; // first construction in a fresh process builds the shared basic tables
    const double constructMs = ms(clock::now() - t0);

    const auto t1 = clock::now();
    const WaveTable saw = buildTable(sawSpectrum());
    const WaveTable tri = buildTable(triangleSpectrum());
    const WaveTable sineT = buildTable(sineSpectrum());
    const double basicMs = ms(clock::now() - t1);

    const auto t2 = clock::now();
    auto set = makeCustomWaveSet(WaveBank::defaultCustomHarmonics());
    const double customMs = ms(clock::now() - t2);

    WARN("WaveBank construction: " << constructMs << " ms; 3 basic tables rebuilt: " << basicMs
                                   << " ms; 8 custom tables: " << customMs << " ms");

    REQUIRE(saw.mip[0][kTableSize] == saw.mip[0][0]);
    REQUIRE(tri.mip[0][kTableSize] == tri.mip[0][0]);
    REQUIRE(sineT.mip[0][kTableSize] == sineT.mip[0][0]);
    REQUIRE(basicMs + customMs < 50.0);
    REQUIRE(constructMs < 50.0);
    REQUIRE(set->tables.size() == 8);
}
