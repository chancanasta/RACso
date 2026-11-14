#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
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

// Harmonic recipes are kept with a peak of at most 1 (the editor's bar range). The tables are
// peak-normalised, so scaling a whole recipe never changes the sound. Negative and non-finite
// harmonics become 0; a recipe whose largest harmonic exceeds 1 is scaled by 1 / peak (so its
// peak becomes exactly 1, ratios kept); a recipe with a peak of at most 1 is left unchanged.
void limitHarmonicPeak(std::array<float, kCustomHarmonics>& harmonics) noexcept;

// Builds the eight tables for the given harmonic recipes (message thread, allocates).
std::unique_ptr<CustomWaveSet> makeCustomWaveSet(const CustomWaveSet::Harmonics& harmonics);

// Custom-set lifetime protocol
// - Sets reach the audio thread only through two atomics: custom_ (live) and pending_ (staged).
//   custom_ only ever moves to a newer generation (compare-exchange on both threads), so a
//   superseded staged set can never become live after a newer publish. The audio thread commits
//   a staged set by making it live first and clearing pending_ afterwards.
// - The audio thread brackets every block with beginAudioBlock() / endAudioBlock() (a sequence
//   counter that is odd while a block is in flight; see AudioBlockScope) and only holds set
//   pointers inside a block. Voices re-read custom() on every render call and never dereference
//   stale table pointers while idle.
// - collectGarbage() frees sets only in a quiet window: the counter is read before and after
//   loading both atomics, and only if both reads are equal and even (no block in flight at any
//   moment of the window) are the sets in neither atomic freed. Otherwise nothing is freed and a
//   later call retries (see the argument above collectGarbage() in WaveBank.cpp). So any number
//   of publishes / stages during a block can never free a set that block may use.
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

    // Any non-audio thread (same mutex). As publishCustom(), but only if no set was published or
    // staged since the caller read `expectedNewest` (customHarmonics(&generation) or a previous
    // return value): returns the generation the set got, or 0 if it was dropped because something
    // newer arrived meanwhile (e.g. a patch load while a harmonic edit was being built), so the
    // latest action wins.
    uint64_t publishCustomIfNewest(std::unique_ptr<CustomWaveSet> set, uint64_t expectedNewest);

    // Any non-audio thread (same mutex). Stages the set: it goes live when the audio thread calls
    // commitPending() (the engine does that once a patch fade has ended). A staged set that was
    // not committed yet is superseded.
    void stageCustom(std::unique_ptr<CustomWaveSet> set);

    // Audio thread, inside a block: makes a staged set live (atomic loads + compare-exchanges; no
    // allocation, no lock). If `veto` is given and set when checked (after the staged set was
    // loaded), nothing happens. Returns true if a set went live.
    bool commitPending(const std::atomic<bool>* veto = nullptr) noexcept;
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

    // Any non-audio thread (same mutex). Frees the sets that can no longer be in use, if it runs
    // in a quiet window (see above). Call periodically (e.g. from a timer) and before publishing;
    // nothing is freed otherwise.
    void collectGarbage();

    // Any non-audio thread (same mutex): the recipes of the newest set published or staged (what
    // the patch sounds like once a pending swap has happened).
    CustomWaveSet::Harmonics customHarmonics() const;
    // As above, also reporting that set's generation (the newest generation handed out so far).
    CustomWaveSet::Harmonics customHarmonics(uint64_t* newestGeneration) const;

    // Number of sets this bank still owns (live, staged and not yet freed). Tests.
    int ownedSetCount() const;

    // Eight original harmonic recipes (soft saw, hollow, organ, bell, reed, formant, bright
    // pad, tri-comb), each with at least one non-zero harmonic and normalised to a peak of exactly 1.
    static CustomWaveSet::Harmonics defaultCustomHarmonics();

private:
    friend struct WaveBankTestAccess; // tests: injects work between collectGarbage()'s loads

    struct Owned
    {
        std::unique_ptr<CustomWaveSet> set;
    };
    CustomWaveSet* adopt(std::unique_ptr<CustomWaveSet> set);         // caller holds mutex_
    CustomWaveSet* publishLocked(std::unique_ptr<CustomWaveSet> set); // caller holds mutex_
    static void advanceLive(std::atomic<const CustomWaveSet*>& live, const CustomWaveSet* set) noexcept;

    std::atomic<const CustomWaveSet*> custom_{nullptr};
    std::atomic<const CustomWaveSet*> pending_{nullptr};
    std::atomic<uint64_t> audioSeq_{0}; // odd while an audio block is in flight
    mutable std::mutex mutex_;          // guards owned_ / nextGeneration_ (never the audio thread)
    std::vector<Owned> owned_;
    uint64_t nextGeneration_ = 0;
    std::function<void()> betweenLoadsHook_; // set only by WaveBankTestAccess
};
} // namespace racso
