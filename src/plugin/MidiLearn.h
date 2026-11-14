#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

namespace racso
{
// MIDI CC learn: maps (channel, controller) pairs to parameters. Mappings are global (the processor
// stores them in Settings "midiLearn"); each parameter has at most one CC and each CC drives at most
// one parameter.
//
// Threading
// - The mapping table is a fixed 16 x 128 array of atomics holding parameter indices (-1: none), so
//   the audio thread's lookup never locks or allocates. Only the message thread writes it.
// - handleCC (audio thread) pushes events into a fixed-capacity lock-free SPSC FIFO: "set parameter
//   i to v" for a mapped CC, or "learned (channel, cc) for parameter i" for the first CC after arm().
//   dispatchPending (message thread; the processor's 30 Hz timer) drains it: it installs learned
//   mappings and calls setValueNotifyingHost. When the FIFO is full a value is dropped (the next one
//   repairs it); a capture is never dropped: the learn simply stays armed for the next CC.
// - arm / disarm / clear / fromTree / toTree / mappingFor: message thread.
//
// Channel-mode messages (CC 120-127: all sound off, reset controllers, all notes off, ...) are never
// learnable: an armed learn ignores them (they reach the engine as usual) and install / fromTree
// refuse them, so a stray "all notes off" from a host's transport stop can never be captured and
// then swallowed forever.
class MidiLearn
{
public:
    static constexpr int kChannels = 16, kControllers = 128;
    static constexpr int kFifoCapacity = 1024;
    static constexpr int kFirstChannelModeCC = 120; // CCs >= this are channel-mode messages

    static constexpr bool isLearnable(int cc) noexcept { return cc >= 0 && cc < kFirstChannelModeCC; }

    struct Mapping
    {
        int channel = 0; // 1..16
        int cc = -1;     // 0..127
    };

    // Takes the processor's parameter list (fixed after construction).
    explicit MidiLearn(juce::AudioProcessor&);

    // The next CC (any channel) is mapped to paramId. Unknown IDs are ignored.
    void arm(const juce::String& paramId);
    void disarm();
    bool isArmed() const noexcept { return armed_.load(std::memory_order_acquire) >= 0; }
    juce::String armedParam() const; // empty when not armed

    // Audio thread (lock-free, no allocation). channel 1..16, cc 0..127, value 0..127. Channel-mode
    // CCs (>= 120) are ignored, also while armed.
    void handleCC(int channel, int cc, int value) noexcept;
    // Audio thread: whether this CC is currently mapped (its built-in handling is then skipped).
    bool isMapped(int channel, int cc) const noexcept;
    // Audio thread: whether handleCC would consume this CC (mapped, or captured by an armed learn).
    bool consumes(int channel, int cc) const noexcept { return isLearnable(cc) && (isArmed() || isMapped(channel, cc)); }

    void clear(const juce::String& paramId);
    void clearAll();
    std::optional<Mapping> mappingFor(const juce::String& paramId) const;

    // <MidiLearn><Map param="flt.cutoff" channel="1" cc="74"/>...</MidiLearn>
    juce::ValueTree toTree() const;
    void fromTree(const juce::ValueTree&); // replaces every mapping; invalid entries are skipped

    // Message thread: applies queued values and learned mappings. Returns true if a mapping changed.
    bool dispatchPending();

    // Message thread: called after a learn, clear or clearAll changed the mappings (not by fromTree).
    std::function<void()> onMappingsChanged;

private:
    enum class EventType : uint8_t { Value, Learned };
    struct Event
    {
        EventType type = EventType::Value;
        uint8_t channel = 0, cc = 0, value = 0;
        int16_t param = -1;
    };

    static int slot(int channel, int cc) noexcept { return (channel - 1) * kControllers + cc; }
    int indexOf(const juce::String& paramId) const;
    bool push(const Event&) noexcept;
    bool install(int param, int channel, int cc); // message thread; false for a channel-mode CC
    bool removeParam(int param);                  // message thread
    void changed();

    std::vector<juce::RangedAudioParameter*> params_; // immutable after construction
    std::array<std::atomic<int16_t>, kChannels * kControllers> table_;
    std::atomic<int> armed_ { -1 };

    juce::AbstractFifo fifo_ { kFifoCapacity };
    std::array<Event, kFifoCapacity> events_ {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiLearn)
};
} // namespace racso
