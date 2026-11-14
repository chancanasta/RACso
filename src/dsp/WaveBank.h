#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "dsp/WaveTable.h"

namespace racso
{
constexpr int kNumCustomWaves = 8;

struct CustomWaveSet
{
    using Harmonics = std::array<std::array<float, kCustomHarmonics>, kNumCustomWaves>;

    Harmonics harmonics{};
    std::array<WaveTable, kNumCustomWaves> tables;

    CustomWaveSet() noexcept { ++live_; }
    CustomWaveSet(const CustomWaveSet&) = delete;
    CustomWaveSet& operator=(const CustomWaveSet&) = delete;
    ~CustomWaveSet() { --live_; }

    // Number of CustomWaveSet instances currently alive (test hook for retirement checks).
    static int liveCount() noexcept { return live_.load(); }

private:
    static inline std::atomic<int> live_{0};
};

// Builds the eight tables for the given harmonic recipes (message thread, allocates).
std::unique_ptr<CustomWaveSet> makeCustomWaveSet(const CustomWaveSet::Harmonics& harmonics);

class WaveBank
{
public:
    // The saw / triangle / sine tables are built once per process (thread-safe function-local
    // static) and shared by all WaveBank instances. The constructor also publishes the default
    // custom set (defaultCustomHarmonics()), which counts as the first publish.
    WaveBank();
    ~WaveBank();
    WaveBank(const WaveBank&) = delete;
    WaveBank& operator=(const WaveBank&) = delete;

    const WaveTable& saw() const;
    const WaveTable& triangle() const;
    const WaveTable& sine() const;

    // Audio thread: acquire-load of the live set; never null (the constructor publishes the defaults).
    const CustomWaveSet* custom() const noexcept { return custom_.load(std::memory_order_acquire); }

    // Message thread only. Swaps in a new set (release). The set that was live stays
    // allocated until two further publishes have happened and collectGarbage() has run,
    // so an audio block that grabbed the old pointer just before the swap stays valid.
    void publishCustom(std::unique_ptr<CustomWaveSet> set);

    // Message thread only. Frees every retired set except the immediately previous one.
    // Call periodically (e.g. from a timer); retired sets accumulate until it runs.
    void collectGarbage();

    // Eight original harmonic recipes (soft saw, hollow, organ, bell, reed, formant, bright
    // pad, tri-comb), each with at least one non-zero harmonic.
    static CustomWaveSet::Harmonics defaultCustomHarmonics();

private:
    std::atomic<const CustomWaveSet*> custom_{nullptr};
    std::vector<std::unique_ptr<CustomWaveSet>> retired_; // oldest first; message thread only
    std::unique_ptr<CustomWaveSet> current_;              // owns *custom_; message thread only
};
} // namespace racso
