#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/ChordMemory.h"
#include "dsp/Engine.h"
#include "dsp/ParamSnapshot.h"
#include "dsp/Params.h"
#include "dsp/WaveBank.h"
#include "plugin/Patch.h"
#include "plugin/PresetManager.h"

namespace racso
{

// Threading summary
// - processBlock (audio thread): reads the parameter snapshot (frozen while a patch fade runs),
//   runs the engine, and hands MIDI program changes to the message thread through an atomic
//   that a 30 Hz message-thread timer drains (no OS call, no lock); it never loads presets,
//   touches files, allocates or locks.
// - applyPatch / setStateInformation: any non-audio thread. Some hosts call setStateInformation
//   off the message thread (even during playback); everything applyPatch touches is safe there:
//   parameter values go through setValueNotifyingHost (atomic), the new custom wave set is staged
//   on the WaveBank (under a mutex the audio thread never takes) and swapped in by the audio
//   thread after the fade, the chord memory publishes through its double buffer and the engine
//   fade is an atomic flag.
// - Preset browsing (presets()) and program changes: message thread.
// - On-screen keyboard and wheels (message thread) reach the audio thread through UiMidiQueue,
//   a lock-free single-producer / single-consumer FIFO that processBlock drains. The keyboard's
//   juce::MidiKeyboardState is only ever touched on the message thread (its internal lock is
//   never taken by the audio thread).

// Fixed-capacity SPSC queue of short MIDI messages (status + up to two data bytes).
// Producer: message thread only. Consumer: audio thread only. No allocation, no locks.
class UiMidiQueue
{
public:
    static constexpr int kCapacity = 512;

    // Returns false (message dropped) when full.
    bool push(uint8_t status, uint8_t d1, uint8_t d2) noexcept;
    // Calls fn(const uint8_t* bytes, int size) for every queued message, oldest first.
    template <typename Fn>
    void drain(Fn&& fn) noexcept
    {
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        fifo_.prepareToRead(fifo_.getNumReady(), start1, size1, start2, size2);
        for (int i = 0; i < size1; ++i)
            emit(messages_[static_cast<size_t>(start1 + i)], fn);
        for (int i = 0; i < size2; ++i)
            emit(messages_[static_cast<size_t>(start2 + i)], fn);
        fifo_.finishedRead(size1 + size2);
    }
    int numReady() const noexcept { return fifo_.getNumReady(); }

private:
    template <typename Fn>
    static void emit(uint32_t packed, Fn& fn) noexcept
    {
        const uint8_t bytes[3] = { static_cast<uint8_t>(packed & 0xFF), static_cast<uint8_t>((packed >> 8) & 0xFF),
                                   static_cast<uint8_t>((packed >> 16) & 0xFF) };
        const int type = bytes[0] & 0xF0;
        fn(bytes, type == 0xC0 || type == 0xD0 ? 2 : 3);
    }

    juce::AbstractFifo fifo_ { kCapacity };
    std::array<uint32_t, kCapacity> messages_ {};
};

class RacsoProcessor final : public juce::AudioProcessor, private juce::Timer, private juce::MidiKeyboardState::Listener
{
public:
    // Installed by the plugin entry point (and UI tests) so this library never depends on the UI
    // library. Unset -> createEditor() returns a juce::GenericAudioProcessorEditor.
    static inline std::function<juce::AudioProcessorEditor*(RacsoProcessor&)> editorFactory;

    // userPresetFolderOverride: tests; empty -> %USERPROFILE%\Documents\RACso\Presets.
    explicit RacsoProcessor(juce::File userPresetFolderOverride = {});
    ~RacsoProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "RACso"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    // Presets are browsed through presets(); MIDI program changes select them directly.
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    // Patch XML (see Patch.h) plus <State currentPreset="name"/>.
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // Any non-audio thread: fade the sounding voices out (engine flag), then apply the patch.
    void applyPatch(const Patch&);
    Patch capturePatch(const juce::String& name, const juce::String& category) const;

    // Message thread: program change n -> presets().load(n) when n < presets().size().
    void handleProgramChange(int program);
    // Message thread: handle a program change posted by processBlock now (the timer does this
    // every ~33 ms; tests call it directly).
    void dispatchPendingProgramChange();

    WaveBank& waveBank() noexcept { return engine_.waveBank(); }
    const WaveBank& waveBank() const noexcept { return engine_.waveBank(); }
    ChordMemory& chordMemory() noexcept { return engine_.chordMemory(); }
    const ChordMemory& chordMemory() const noexcept { return engine_.chordMemory(); }
    const Engine& engine() const noexcept { return engine_; }
    PresetManager& presets() noexcept { return presets_; }

    // On-screen keyboard state (message thread only); its note events are queued to the audio
    // thread. Lives here so held notes survive the editor being closed and reopened.
    juce::MidiKeyboardState& keyboardState() noexcept { return keyboardState_; }
    // Message thread: queue pitch bend (-1..1) / mod wheel CC 1 (0..1) for the next block (channel 1).
    void sendPitchBend(float bipolar);
    void sendModWheel(float unipolar);
    UiMidiQueue& uiMidi() noexcept { return uiMidi_; }

    // Last pitch bend (-1..1) / CC 1 (0..1) received from the host MIDI input (for the wheels'
    // visuals; written by the audio thread) and a counter bumped on every such message.
    float lastHostPitchBend() const noexcept { return hostBend_.load(std::memory_order_relaxed); }
    float lastHostModWheel() const noexcept { return hostModWheel_.load(std::memory_order_relaxed); }
    uint32_t hostWheelSerial() const noexcept { return hostWheelSerial_.load(std::memory_order_acquire); }

    juce::AudioProcessorValueTreeState apvts;

private:
    void timerCallback() override; // message thread: pending program change + wave-set GC
    void handleNoteOn(juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void handleNoteOff(juce::MidiKeyboardState*, int channel, int note, float velocity) override;

    ParamSnapshot snapshot_; // after apvts: resolves its parameter pointers from it
    Engine engine_;
    PresetManager presets_;
    std::atomic<int> pendingProgram_ { -1 };
    juce::MidiKeyboardState keyboardState_;
    UiMidiQueue uiMidi_;
    juce::MidiBuffer merged_; // UI MIDI + host MIDI; storage reserved up front, reused every block
    std::atomic<float> hostBend_ { 0.0f }, hostModWheel_ { 0.0f };
    std::atomic<uint32_t> hostWheelSerial_ { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RacsoProcessor)
};

} // namespace racso
