#include "dsp/Arpeggiator.h"

#include <algorithm>
#include <cmath>

namespace racso
{
namespace
{
constexpr uint32_t kSeed = 0x2545F491u;
constexpr double kEps = 1e-9;
} // namespace

void Arpeggiator::prepare(double sampleRate)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
}

void Arpeggiator::reset()
{
    allNotesOff();
    orderCounter_ = 0;
    sustain_ = false;
    patLen_ = 0;
    rng_ = kSeed;
    freeNext_ = 0.0;
    expectedPpq_ = 0.0;
}

void Arpeggiator::allNotesOff()
{
    nNotes_ = 0;
    downCount_ = 0;
    dirty_ = true;
    counter_ = 0;
    lastRandomIdx_ = -1;
    nQueue_ = 0;
    nSounding_ = 0;
    running_ = false;
    wasHostSync_ = false;
    lastStep_ = INT64_MIN;
}

void Arpeggiator::flushSounding(std::vector<ArpEvent>& out) noexcept
{
    for (int i = 0; i < nSounding_; ++i)
        out.push_back({ 0, sounding_[static_cast<size_t>(i)], 0.0f, false });
    nSounding_ = 0;
}

void Arpeggiator::stopAll(std::vector<ArpEvent>& out)
{
    flushSounding(out);
    allNotesOff();
}

void Arpeggiator::noteOn(int note, float vel)
{
    if (downCount_ == 0 && nNotes_ > 0)
    {
        // All keys were up (latch / pedal kept the pattern alive): this key starts a new pattern.
        nNotes_ = 0;
        counter_ = 0;
        lastRandomIdx_ = -1;
        dirty_ = true;
    }
    for (int i = 0; i < nNotes_; ++i)
    {
        HeldNote& h = notes_[static_cast<size_t>(i)];
        if (h.note == note)
        {
            if (!h.down)
            {
                h.down = true;
                ++downCount_;
            }
            h.vel = vel;
            h.order = ++orderCounter_;
            dirty_ = true;
            return;
        }
    }
    if (nNotes_ >= kMaxNotes)
        return;
    notes_[static_cast<size_t>(nNotes_++)] = { note, vel, true, ++orderCounter_ };
    ++downCount_;
    dirty_ = true;
}

void Arpeggiator::noteOff(int note)
{
    // The entry stays (marked up) so latch / the pedal can keep it; process() drops it otherwise.
    for (int i = 0; i < nNotes_; ++i)
    {
        HeldNote& h = notes_[static_cast<size_t>(i)];
        if (h.note == note && h.down)
        {
            h.down = false;
            --downCount_;
            return;
        }
    }
}

void Arpeggiator::removeNoteAt(int idx) noexcept
{
    for (int i = idx; i + 1 < nNotes_; ++i)
        notes_[static_cast<size_t>(i)] = notes_[static_cast<size_t>(i + 1)];
    --nNotes_;
    dirty_ = true;
}

float Arpeggiator::currentVelocity() const noexcept
{
    float vel = 1.0f;
    uint32_t best = 0;
    for (int i = 0; i < nNotes_; ++i)
    {
        const HeldNote& h = notes_[static_cast<size_t>(i)];
        if (h.order >= best)
        {
            best = h.order;
            vel = h.vel;
        }
    }
    return vel;
}

uint32_t Arpeggiator::nextRandom() noexcept
{
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

void Arpeggiator::rebuildPattern(ArpMode mode, int octaves) noexcept
{
    octaves = std::clamp(octaves, 1, 4);

    std::array<int, kMaxNotes> base{};
    std::array<int, kMaxNotes> idx{};
    for (int i = 0; i < nNotes_; ++i)
        idx[static_cast<size_t>(i)] = i;
    if (mode == ArpMode::Order)
        std::sort(idx.begin(), idx.begin() + nNotes_, [this](int a, int b)
                  { return notes_[static_cast<size_t>(a)].order < notes_[static_cast<size_t>(b)].order; });
    else
        std::sort(idx.begin(), idx.begin() + nNotes_, [this](int a, int b)
                  { return notes_[static_cast<size_t>(a)].note < notes_[static_cast<size_t>(b)].note; });
    for (int i = 0; i < nNotes_; ++i)
        base[static_cast<size_t>(i)] = notes_[static_cast<size_t>(idx[static_cast<size_t>(i)])].note;

    std::array<int, kMaxPattern> seq{};
    int n = 0;
    for (int o = 0; o < octaves; ++o)
        for (int i = 0; i < nNotes_ && n < kMaxPattern; ++i)
        {
            const int v = base[static_cast<size_t>(i)] + 12 * o;
            if (v <= 127)
                seq[static_cast<size_t>(n++)] = v;
        }

    int len = 0;
    auto add = [this, &len](int v)
    {
        if (len < kMaxPattern)
            pattern_[static_cast<size_t>(len++)] = v;
    };
    switch (mode)
    {
        case ArpMode::Down:
            for (int i = n - 1; i >= 0; --i)
                add(seq[static_cast<size_t>(i)]);
            break;
        case ArpMode::UpDown:
            for (int i = 0; i < n; ++i)
                add(seq[static_cast<size_t>(i)]);
            for (int i = n - 2; i >= 1; --i)
                add(seq[static_cast<size_t>(i)]);
            break;
        default: // Up, Order, Random
            for (int i = 0; i < n; ++i)
                add(seq[static_cast<size_t>(i)]);
            break;
    }
    patLen_ = len;
    patMode_ = mode;
    patOctaves_ = octaves;
    dirty_ = false;
}

void Arpeggiator::push(double t, int note, float vel, bool on) noexcept
{
    queue_[static_cast<size_t>(nQueue_++)] = { t, note, vel, on };
}

void Arpeggiator::markSounding(int note) noexcept
{
    if (nSounding_ < kMaxSounding)
        sounding_[static_cast<size_t>(nSounding_++)] = note;
}

void Arpeggiator::unmarkSounding(int note) noexcept
{
    for (int i = 0; i < nSounding_; ++i)
        if (sounding_[static_cast<size_t>(i)] == note)
        {
            sounding_[static_cast<size_t>(i)] = sounding_[static_cast<size_t>(nSounding_ - 1)];
            --nSounding_;
            return;
        }
}

void Arpeggiator::triggerStep(double tGrid, double stepLen, int parity, const ArpParams& p) noexcept
{
    if (patLen_ == 0 || nQueue_ + 2 > kQueueSize)
        return;

    int idx;
    if (p.mode == ArpMode::Random)
    {
        if (patLen_ == 1)
            idx = 0;
        else if (lastRandomIdx_ < 0)
            idx = static_cast<int>(nextRandom() % static_cast<uint32_t>(patLen_));
        else // never the same entry twice in a row
            idx = (lastRandomIdx_ + 1 + static_cast<int>(nextRandom() % static_cast<uint32_t>(patLen_ - 1))) % patLen_;
        lastRandomIdx_ = idx;
    }
    else
        idx = static_cast<int>(counter_ % static_cast<uint32_t>(patLen_));
    ++counter_;

    const double swing = std::clamp(static_cast<double>(p.swing), 0.0, 0.75);
    const double gate = std::clamp(static_cast<double>(p.gate), 0.05, 1.0);
    const double tOn = tGrid + (parity != 0 ? swing * stepLen * 0.5 : 0.0);
    // The off ends one full sample before the next grid step. The next on is computed from a
    // different expression (host ppq or freeNext_), so the two times can differ by rounding noise;
    // a whole sample of margin guarantees this off is emitted before the next same-pitch on.
    const double tOff = std::max(tOn, std::min(tOn + gate * stepLen, tGrid + stepLen - 1.0));
    const int note = pattern_[static_cast<size_t>(idx)];
    const float vel = currentVelocity();
    push(tOn, note, vel, true);
    push(tOff, note, vel, false);
}

void Arpeggiator::process(int numSamples, const ArpParams& p, const HostTransport& host, double samplePos,
                          std::vector<ArpEvent>& out)
{
    out.clear();
    if (numSamples <= 0)
        return;

    if (!p.on)
    {
        stopAll(out);
        return;
    }

    // Drop released notes unless latch or the pedal holds them.
    if (!p.latch && !sustain_)
        for (int i = nNotes_ - 1; i >= 0; --i)
            if (!notes_[static_cast<size_t>(i)].down)
                removeNoteAt(i);

    if (nNotes_ == 0)
    {
        flushSounding(out);
        nQueue_ = 0;
        running_ = false;
        wasHostSync_ = false;
        lastStep_ = INT64_MIN;
        return;
    }

    if (dirty_ || p.mode != patMode_ || std::clamp(p.octaves, 1, 4) != patOctaves_)
        rebuildPattern(p.mode, p.octaves);

    if (!running_)
    {
        running_ = true;
        counter_ = 0;
        lastRandomIdx_ = -1;
        freeNext_ = samplePos;
        wasHostSync_ = false;
        lastStep_ = INT64_MIN;
    }

    const double blockEnd = samplePos + numSamples;
    const double divBeats = divisionBeats(p.div);
    const double bpm = host.bpm > 0.0 ? host.bpm : 120.0;
    const bool hostSync = p.sync && host.playing;

    if (hostSync)
    {
        const double bps = bpm / 60.0 / sampleRate_; // beats per sample
        const double stepLen = divBeats / bps;
        const double ppq0 = host.ppqPosition;
        const double ppq1 = ppq0 + numSamples * bps;
        if (!wasHostSync_ || std::abs(ppq0 - expectedPpq_) > 1e-3)
            lastStep_ = INT64_MIN; // start, or the transport jumped / looped
        const auto kFirst = static_cast<int64_t>(std::ceil(ppq0 / divBeats - kEps));
        const double kEnd = ppq1 / divBeats - kEps;
        for (int64_t k = kFirst; static_cast<double>(k) < kEnd; ++k)
        {
            if (k <= lastStep_)
                continue;
            const double tGrid = std::max(samplePos, samplePos + (static_cast<double>(k) * divBeats - ppq0) / bps);
            triggerStep(tGrid, stepLen, static_cast<int>(k & 1), p);
            lastStep_ = k;
        }
        expectedPpq_ = ppq1;
        wasHostSync_ = true;
    }
    else
    {
        if (wasHostSync_)
        {
            freeNext_ = samplePos;
            wasHostSync_ = false;
        }
        const double stepLen = p.sync ? divBeats * 60.0 * sampleRate_ / bpm
                                      : sampleRate_ / std::max(static_cast<double>(p.rateHz), 0.01);
        while (freeNext_ < blockEnd)
        {
            triggerStep(freeNext_, stepLen, static_cast<int>(counter_ & 1u), p);
            freeNext_ += stepLen;
        }
    }

    // Emit what falls inside this sub-block: ordered by time, note-offs first at equal times.
    Scheduled due[kQueueSize];
    int nDue = 0, nKeep = 0;
    for (int i = 0; i < nQueue_; ++i)
    {
        const Scheduled& s = queue_[static_cast<size_t>(i)];
        if (s.t < blockEnd)
            due[nDue++] = s;
        else
            queue_[static_cast<size_t>(nKeep++)] = s;
    }
    nQueue_ = nKeep;
    // Insertion sort (stable, allocation-free; nDue is tiny).
    for (int i = 1; i < nDue; ++i)
    {
        const Scheduled key = due[i];
        int j = i - 1;
        while (j >= 0 && (due[j].t > key.t || (due[j].t == key.t && due[j].on && !key.on)))
        {
            due[j + 1] = due[j];
            --j;
        }
        due[j + 1] = key;
    }
    for (int i = 0; i < nDue; ++i)
    {
        const Scheduled& s = due[i];
        const int off = static_cast<int>(std::clamp(std::llround(s.t - samplePos), 0ll,
                                                    static_cast<long long>(numSamples - 1)));
        out.push_back({ off, s.note, s.vel, s.on });
        if (s.on)
            markSounding(s.note);
        else
            unmarkSounding(s.note);
    }
}
} // namespace racso
