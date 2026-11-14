#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "dsp/Choices.h"
#include "dsp/HostTransport.h"
#include "dsp/Tempo.h"

namespace racso
{
// Arpeggiator settings (arp.* parameters). Plain data.
struct ArpParams
{
    bool on = false;
    ArpMode mode = ArpMode::Up;
    int octaves = 1;
    float rateHz = 6.0f; // free rate (sync off)
    bool sync = true;
    Division div = Division::Div1_16;
    float gate = 0.6f;  // 0.05..1 of the step
    bool latch = false;
    float swing = 0.0f; // 0..0.75
};

// A note event produced by the arpeggiator. `offset` is a sample offset inside the sub-block that
// was passed to process().
struct ArpEvent
{
    int offset = 0;
    int note = 0;
    float vel = 1.0f;
    bool on = true;
};

// Sample-accurate arpeggiator.
//
// Timing. With sync on and the host playing, steps are locked to the host PPQ grid (the step with
// grid index k starts at ppq = k * divisionBeats). Otherwise the arpeggiator free-runs from the
// first key press: at HostTransport::bpm when synced (the engine passes the host's tempo when it
// reports one, even while stopped, else tempo.internal), at rateHz when not. Every second step is delayed by swing * stepLength / 2. A
// note lasts gate * stepLength, but ends at least one sample before the next grid step, so a
// note-off is always emitted before the next note-on (even of the same pitch) and never cuts it.
//
// Held notes. Latch (or the sustain pedal, see setSustain) keeps released notes in the pattern;
// the next key press after all keys were up starts a new pattern. Without latch, releasing every
// key stops the pattern and sends note-offs for the sounding arp note.
//
// Random mode uses a xorshift generator seeded with a fixed value in reset(), so runs are
// reproducible.
//
// Allocation- and lock-free: all state lives in fixed arrays. process() clears `out` and only
// push_back's within its capacity (reserve >= 64 once, outside the audio thread).
class Arpeggiator
{
public:
    static constexpr int kMaxNotes = 64;      // held notes (after chord expansion)
    static constexpr int kMaxPattern = 128;   // pattern entries (notes x octaves)
    static constexpr int kQueueSize = 64;     // scheduled events
    static constexpr int kMaxSounding = 16;

    void prepare(double sampleRate);
    void reset(); // forgets everything silently (no events) and reseeds the RNG

    void noteOn(int note, float vel);
    void noteOff(int note);
    void setSustain(bool down) noexcept { sustain_ = down; }
    void allNotesOff(); // silent panic: forget held notes and pending events (voices are killed by the caller)

    // Emits note-offs (offset 0) for every sounding arp note, then forgets held notes.
    void stopAll(std::vector<ArpEvent>& out);

    // Advances the arpeggiator over `numSamples` samples starting at absolute time `samplePos` (any
    // monotonic sample clock that is contiguous between calls) and returns the events inside this
    // sub-block, ordered by offset (note-offs before note-ons at the same offset).
    // `host.ppqPosition` is the play-head position at the first sample of the sub-block.
    void process(int numSamples, const ArpParams& p, const HostTransport& host, double samplePos,
                 std::vector<ArpEvent>& out);

    int heldNoteCount() const noexcept { return nNotes_; }
    int soundingCount() const noexcept { return nSounding_; }

private:
    struct HeldNote
    {
        int note = 0;
        float vel = 1.0f;
        bool down = false;
        uint32_t order = 0;
    };

    struct Scheduled
    {
        double t = 0.0;
        int note = 0;
        float vel = 1.0f;
        bool on = true;
    };

    void removeNoteAt(int idx) noexcept;
    void rebuildPattern(ArpMode mode, int octaves) noexcept;
    void triggerStep(double tGrid, double stepLen, int parity, const ArpParams& p) noexcept;
    float currentVelocity() const noexcept;
    uint32_t nextRandom() noexcept;
    void push(double t, int note, float vel, bool on) noexcept;
    void markSounding(int note) noexcept;
    void unmarkSounding(int note) noexcept;
    void flushSounding(std::vector<ArpEvent>& out) noexcept;

    double sampleRate_ = 48000.0;

    std::array<HeldNote, kMaxNotes> notes_{};
    int nNotes_ = 0;
    int downCount_ = 0;
    uint32_t orderCounter_ = 0;
    bool sustain_ = false;
    bool dirty_ = true;

    std::array<int, kMaxPattern> pattern_{};
    int patLen_ = 0;
    ArpMode patMode_ = ArpMode::Up;
    int patOctaves_ = 1;
    uint32_t counter_ = 0; // steps played in the current pattern
    int lastRandomIdx_ = -1;
    uint32_t rng_ = 0x2545F491u;

    std::array<Scheduled, kQueueSize> queue_{};
    int nQueue_ = 0;
    std::array<int, kMaxSounding> sounding_{};
    int nSounding_ = 0;

    bool running_ = false;
    double freeNext_ = 0.0; // absolute time of the next free-run step
    bool wasHostSync_ = false;
    double expectedPpq_ = 0.0;
    int64_t lastStep_ = INT64_MIN; // last host grid step triggered
};
} // namespace racso
