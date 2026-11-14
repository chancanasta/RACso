#pragma once

#include <atomic>
#include <vector>

namespace racso
{
// Chord memory: a set of up to 8 intervals (semitones above the lowest learned note, which is 0)
// that every incoming note is expanded into.
//
// Threading. beginLearn() / endLearn() are called from the UI (message thread) and only touch
// atomic flags. While learning is on, the audio thread calls noteOnDuringLearn() for every note
// played (the notes also sound normally); each call publishes the updated interval set through a
// double buffer with an atomic index, so expand() on the audio thread never locks or allocates.
// setIntervals() (patch load, message thread) publishes the same way and is not meant to be called
// concurrently with learning. intervals() returns a reference to the currently published buffer
// (audio thread use); a later publish reuses the other buffer, so message-thread readers (patch
// capture) must use copyIntervals(), which copies under a sequence counter and retries if a publish
// overlapped the copy.
class ChordMemory
{
public:
    static constexpr int kMaxIntervals = 8;

    ChordMemory();

    void beginLearn();
    void endLearn();
    bool isLearning() const noexcept { return learning_.load(std::memory_order_acquire); }

    // Audio thread, only while learning (ignored otherwise).
    void noteOnDuringLearn(int note) noexcept;

    bool hasChord() const noexcept { return !intervals().empty(); }
    const std::vector<int>& intervals() const noexcept
    {
        return buf_[static_cast<size_t>(active_.load(std::memory_order_acquire))];
    }
    void setIntervals(std::vector<int> v);

    // Message thread (allocates): a consistent copy of the published intervals.
    std::vector<int> copyIntervals() const;

    // out = { note + interval } for every interval (clamped to 0..127, duplicates removed), or just
    // { note } when there is no chord. `out` is cleared first; reserve >= 8 to stay allocation-free.
    void expand(int note, std::vector<int>& out) const;

private:
    void publish(const int* data, int n) noexcept;

    std::atomic<bool> learning_ { false };
    std::atomic<bool> clearPending_ { false };
    std::vector<int> buf_[2];
    std::atomic<int> active_ { 0 };
    std::atomic<unsigned> seq_ { 0 }; // odd while publish() is writing a buffer
    int captured_[kMaxIntervals] = {}; // audio thread only
    int nCaptured_ = 0;
};
} // namespace racso
