#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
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
    uint64_t generation = 0; // assigned by WaveBank on publish / stage; newer sets are larger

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

// Custom-set lifetime protocol
// - Sets reach the audio thread only through two atomics: custom_ (live) and pending_ (staged).
//   custom_ only ever moves to a newer generation (compare-exchange on both threads), so a
//   superseded staged set can never become live after a newer publish.
// - The audio thread brackets every block with beginAudioBlock() / endAudioBlock() (a sequence
//   counter that is odd while a block is in flight; see AudioBlockScope) and only takes set
//   pointers from the two atomics inside a block. Voices re-read custom() on every render call
//   and never dereference stale table pointers while idle.
// - collectGarbage() frees a set only when it is in neither atomic AND no block that could have
//   picked it up is still in flight. The first time a set is seen unreachable, the sequence
//   counter is recorded. The set is freed at once if no block was in flight then; otherwise
//   it is freed once the counter has moved on (that block has ended, and later blocks can no
//   longer reach the set). So any number of publishes / stages inside one audio block can never
//   free a set that block may still use. With no audio thread running, unreachable sets are
//   freed by the next collectGarbage().
class WaveBank
{
public:
    // The saw / triangle / sine tables are built once per process (thread-safe function-local
    // static) and shared by all WaveBank instances. The constructor also publishes the default
    // custom set (defaultCustomHarmonics()).
    WaveBank();
    ~WaveBank();
    WaveBank(const WaveBank&) = delete;
    WaveBank& operator=(const WaveBank&) = delete;

    const WaveTable& saw() const;
    const WaveTable& triangle() const;
    const WaveTable& sine() const;

    // Audio thread (inside a block): the live set; never null (the constructor publishes defaults).
    const CustomWaveSet* custom() const noexcept { return custom_.load(std::memory_order_seq_cst); }

    // Any non-audio thread (serialised by a mutex the audio thread never takes; hosts may call
    // setStateInformation off the message thread). Makes the set live immediately; an older
    // staged set is dropped.
    void publishCustom(std::unique_ptr<CustomWaveSet> set);

    // Any non-audio thread (same mutex). Stages the set: it goes live when the audio thread calls
    // commitPending() (the engine does that once a patch fade has ended). A staged set that was
    // not committed yet is superseded.
    void stageCustom(std::unique_ptr<CustomWaveSet> set);

    // Audio thread, inside a block: swaps a staged set in (pointer exchange + compare-exchange;
    // no allocation, no lock). Returns true if a set went live.
    bool commitPending() noexcept;
    // The two halves of commitPending(), for callers that must re-check a condition after taking
    // the staged set (audio thread, inside a block). returnPending() puts it back unless a newer
    // set was staged meanwhile (then it is dropped and later freed by collectGarbage()).
    const CustomWaveSet* takePending() noexcept { return pending_.exchange(nullptr, std::memory_order_seq_cst); }
    bool makeLive(const CustomWaveSet* set) noexcept;
    void returnPending(const CustomWaveSet* set) noexcept;
    bool hasPending() const noexcept { return pending_.load(std::memory_order_seq_cst) != nullptr; }

    // Audio thread: bracket each block (see the protocol above).
    void beginAudioBlock() noexcept { audioSeq_.fetch_add(1, std::memory_order_seq_cst); }
    void endAudioBlock() noexcept { audioSeq_.fetch_add(1, std::memory_order_seq_cst); }
    class AudioBlockScope
    {
    public:
        explicit AudioBlockScope(WaveBank& b) noexcept : bank_(b) { bank_.beginAudioBlock(); }
        ~AudioBlockScope() { bank_.endAudioBlock(); }
        AudioBlockScope(const AudioBlockScope&) = delete;
        AudioBlockScope& operator=(const AudioBlockScope&) = delete;

    private:
        WaveBank& bank_;
    };

    // Any non-audio thread (same mutex). Frees the sets that can no longer be in use (see above).
    // Call periodically (e.g. from a timer) and before publishing; nothing is freed otherwise.
    void collectGarbage();

    // Any non-audio thread (same mutex): the recipes of the newest set published or staged (what
    // the patch sounds like once a pending swap has happened).
    CustomWaveSet::Harmonics customHarmonics() const;

    // Number of sets this bank still owns (live, staged and not yet freed). Tests.
    int ownedSetCount() const;

    // Eight original harmonic recipes (soft saw, hollow, organ, bell, reed, formant, bright
    // pad, tri-comb), each with at least one non-zero harmonic.
    static CustomWaveSet::Harmonics defaultCustomHarmonics();

private:
    struct Owned
    {
        std::unique_ptr<CustomWaveSet> set;
        bool unreachable = false; // seen in neither atomic by an earlier collectGarbage()
        uint64_t seqWhenUnreachable = 0;
    };
    CustomWaveSet* adopt(std::unique_ptr<CustomWaveSet> set); // caller holds mutex_
    static void advanceLive(std::atomic<const CustomWaveSet*>& live, const CustomWaveSet* set) noexcept;

    std::atomic<const CustomWaveSet*> custom_{nullptr};
    std::atomic<const CustomWaveSet*> pending_{nullptr};
    std::atomic<uint64_t> audioSeq_{0}; // odd while an audio block is in flight
    mutable std::mutex mutex_;          // guards owned_ / nextGeneration_ (never the audio thread)
    std::vector<Owned> owned_;
    uint64_t nextGeneration_ = 0;
};
} // namespace racso
