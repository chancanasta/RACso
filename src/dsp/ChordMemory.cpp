#include "dsp/ChordMemory.h"

#include <algorithm>
#include <thread>

namespace racso
{
ChordMemory::ChordMemory()
{
    buf_[0].reserve(kMaxIntervals);
    buf_[1].reserve(kMaxIntervals);
}

void ChordMemory::beginLearn()
{
    clearPending_.store(true, std::memory_order_release); // the audio thread drops its capture
    learning_.store(true, std::memory_order_release);
}

void ChordMemory::endLearn()
{
    learning_.store(false, std::memory_order_release);
}

void ChordMemory::noteOnDuringLearn(int note) noexcept
{
    if (!learning_.load(std::memory_order_acquire))
        return;
    if (clearPending_.exchange(false, std::memory_order_acq_rel))
        nCaptured_ = 0;
    if (nCaptured_ >= kMaxIntervals)
        return;
    for (int i = 0; i < nCaptured_; ++i)
        if (captured_[i] == note)
            return;
    captured_[nCaptured_++] = note;

    int sorted[kMaxIntervals];
    std::copy(captured_, captured_ + nCaptured_, sorted);
    std::sort(sorted, sorted + nCaptured_);
    const int lowest = sorted[0];
    for (int i = 0; i < nCaptured_; ++i)
        sorted[i] -= lowest;
    publish(sorted, nCaptured_);
}

void ChordMemory::setIntervals(std::vector<int> v)
{
    const int n = std::min(static_cast<int>(v.size()), kMaxIntervals);
    publish(v.data(), n);
}

void ChordMemory::publish(const int* data, int n) noexcept
{
    const int next = 1 - active_.load(std::memory_order_relaxed);
    seq_.fetch_add(1, std::memory_order_seq_cst); // odd: writing
    buf_[static_cast<size_t>(next)].assign(data, data + n); // within the reserved capacity: no allocation
    active_.store(next, std::memory_order_seq_cst);
    seq_.fetch_add(1, std::memory_order_seq_cst); // even: stable
}

std::vector<int> ChordMemory::copyIntervals() const
{
    int tmp[kMaxIntervals];
    int n = 0;
    for (;;)
    {
        const unsigned before = seq_.load(std::memory_order_seq_cst);
        if ((before & 1u) == 0u)
        {
            const auto& b = buf_[static_cast<size_t>(active_.load(std::memory_order_seq_cst))];
            n = std::min(static_cast<int>(b.size()), kMaxIntervals);
            std::copy(b.data(), b.data() + n, tmp);
            if (seq_.load(std::memory_order_seq_cst) == before)
                break;
        }
        std::this_thread::yield();
    }
    return std::vector<int>(tmp, tmp + n);
}

void ChordMemory::expand(int note, std::vector<int>& out) const
{
    out.clear();
    const auto& iv = intervals();
    if (iv.empty())
    {
        out.push_back(note);
        return;
    }
    for (int i : iv)
    {
        const int n = std::clamp(note + i, 0, 127);
        if (std::find(out.begin(), out.end(), n) == out.end())
            out.push_back(n);
    }
}
} // namespace racso
