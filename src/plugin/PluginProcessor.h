#pragma once

#include <array>
#include <atomic>
#include <bitset>
#include <cstdint>
#include <functional>
#include <mutex>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/ChordMemory.h"
#include "dsp/Engine.h"
#include "dsp/ParamSnapshot.h"
#include "dsp/Params.h"
#include "dsp/WaveBank.h"
#include "plugin/MidiLearn.h"
#include "plugin/Patch.h"
#include "plugin/PresetManager.h"
#include "plugin/Settings.h"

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
// - On-screen keyboard notes (message thread) reach the audio thread through UiMidiQueue, a
//   lock-free single-producer / single-consumer FIFO that processBlock drains. The keyboard's
//   juce::MidiKeyboardState is only ever touched on the message thread (its internal lock is never
//   taken by the audio thread). The queue carries notes only: a note-on is refused when fewer than
//   kNoteOffHeadroom slots are free or when its note-off and those of all other accepted held notes
//   would not fit afterwards (its note-off is then dropped too), so an accepted note's note-off
//   always fits. prepareToPlay / releaseResources mark the backlog for discarding and
//   processBlockBypassed discards it; after a discard the next processed block releases every UI note
//   the engine is still holding, so no voice is left stuck.
// - Harmonic editor (Task 15): setCustomHarmonics (message thread) records the edit in an "edit
//   chain" (the full 8 x 32 recipes being edited, under editMutex_, never touched by the audio
//   thread) and schedules a job on a single-thread juce::ThreadPool. The job takes the latest
//   recipes (older unbuilt requests are simply superseded: coalescing), builds all eight tables off
//   the message thread and publishes them with WaveBank::publishCustomIfNewest, so they go live
//   immediately (no patch fade) and the audio thread only ever sees complete sets through the
//   bank's atomics. Builds are spaced at least kMinHarmonicBuildIntervalMs apart, so a fast drag
//   gives a steady ~60 Hz stream of updates rather than a build per mouse event. Latest action
//   wins: a patch loaded (staged) after an edit makes that edit's pending publish fail and the next
//   edit rebases on the patch's recipes; an edit made after a patch load is built on top of the
//   patch's recipes and its publish supersedes the staged set. Superseded sets are retired by the
//   existing 30 Hz timer's WaveBank::collectGarbage() (the one GC driver; no separate editor
//   timer). The destructor stops the pool before any member the job uses is destroyed.
// - MIDI learn (Task 16): processBlock hands every host CC to MidiLearn::handleCC (lock-free table
//   lookup + SPSC FIFO, see MidiLearn.h); the 30 Hz timer drains it on the message thread. A CC that
//   is mapped (or captured by an armed learn) is removed from the MIDI the engine sees, so a learned
//   CC 1 / 11 / 64 replaces the built-in handling; unmapped CCs behave as before. Mappings are saved
//   to Settings "midiLearn" whenever they change and loaded at construction.
// - Last patch (Task 17): PresetManager::onLoaded (message thread) writes Settings "lastPatch" after every
//   successful preset load; the Standalone app calls restoreLastPatch() at start-up when it has no saved
//   state (a DAW restores its own state through setStateInformation instead).
// - The wheels are latest-value atomics (pitch bend 0..16383, CC 1 0..127); processBlock emits a
//   bend / CC 1 event only when the value changed since the last block.

// Fixed-capacity SPSC queue of short MIDI messages (status + up to two data bytes).
// Producer: message thread only. Consumer: audio thread only. No allocation, no locks.
class UiMidiQueue
{
public:
    static constexpr int kCapacity = 512;
    static constexpr int kNoteOffHeadroom = 128; // note-ons are refused when fewer slots are free

    // Returns false (message dropped) when full.
    bool push(uint8_t status, uint8_t d1, uint8_t d2) noexcept;
    int freeSpace() const noexcept { return fifo_.getFreeSpace(); }
    // Consumer only: drops up to n of the oldest messages.
    void discard(int n) noexcept
    {
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        fifo_.prepareToRead(n, start1, size1, start2, size2);
        fifo_.finishedRead(size1 + size2);
    }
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
    // settingsFileOverride: tests; empty -> <userPresetFolderOverride>/settings.xml when a preset
    // folder override is given (tests never touch the user's settings), else Settings::file().
    explicit RacsoProcessor(juce::File userPresetFolderOverride = {}, juce::File settingsFileOverride = {});
    ~RacsoProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    // Bypassed: silence, and the queued on-screen notes are discarded; on resume every voice and FX
    // tail is flushed (the host's note-offs during the bypass never arrived).
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "RACso"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // How long sound can ring on after the last note (any thread, a few atomic reads): the longest of
    // the amp release, the delay repeats and the reverb decay that are switched on, capped at 30 s.
    double getTailLengthSeconds() const override;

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
    // Message thread (standalone start-up): load the preset named by Settings "lastPatch" (written on
    // every PresetManager load), or Init when it is missing or no longer exists.
    void restoreLastPatch();

    WaveBank& waveBank() noexcept { return engine_.waveBank(); }
    const WaveBank& waveBank() const noexcept { return engine_.waveBank(); }
    ChordMemory& chordMemory() noexcept { return engine_.chordMemory(); }
    const ChordMemory& chordMemory() const noexcept { return engine_.chordMemory(); }
    const Engine& engine() const noexcept { return engine_; }
    PresetManager& presets() noexcept { return presets_; }
    MidiLearn& midiLearn() noexcept { return midiLearn_; }
    Settings& settings() noexcept { return settings_; }
    // Message thread: apply queued MIDI-learn values / mappings now (the timer does this ~30 Hz).
    void dispatchPendingMidiLearn();

    // On-screen keyboard state (message thread only); its note events are queued to the audio
    // thread. Lives here so held notes survive the editor being closed and reopened.
    juce::MidiKeyboardState& keyboardState() noexcept { return keyboardState_; }
    // Message thread: set the on-screen pitch bend (-1..1) / mod wheel CC 1 (0..1); the next block
    // sends it (channel 1) if it changed. Never uses queue capacity.
    void sendPitchBend(float bipolar);
    void sendModWheel(float unipolar);
    UiMidiQueue& uiMidi() noexcept { return uiMidi_; }

    // Last pitch bend (-1..1) / CC 1 (0..1) received from the host MIDI input (for the wheels'
    // visuals; written by the audio thread) and a counter bumped on every such message.
    float lastHostPitchBend() const noexcept { return hostBend_.load(std::memory_order_relaxed); }
    float lastHostModWheel() const noexcept { return hostModWheel_.load(std::memory_order_relaxed); }
    uint32_t hostWheelSerial() const noexcept { return hostWheelSerial_.load(std::memory_order_acquire); }

    // Harmonic editor (message thread). Replaces custom slot `slot` (0..7) with `harmonics`
    // (through limitHarmonicPeak: negatives -> 0, a peak above 1 is scaled to 1, not clipped); the
    // tables are rebuilt in the background and go live at once.
    // Never changes any oscillator's wave selection.
    void setCustomHarmonics(int slot, const std::array<float, kCustomHarmonics>& harmonics);
    // Message thread: tells the host that saved state changed without a parameter changing (harmonic
    // edits, a learned chord), so it marks the project dirty. Never call it with a lock held.
    void notifyNonParameterStateChanged();
    // The recipes the editor should show: the newest bank set plus edits not built yet.
    CustomWaveSet::Harmonics editableCustomHarmonics() const;
    // Background builds executed so far / nothing requested, building or spacing out (tests).
    int harmonicBuildCount() const noexcept { return harmonicBuilds_.load(std::memory_order_acquire); }
    bool harmonicBuildsIdle() const;
    static constexpr int kMinHarmonicBuildIntervalMs = 15;

    juce::AudioProcessorValueTreeState apvts;

private:
    void runHarmonicBuilds(); // builder thread: builds the latest request until none is pending
    void timerCallback() override; // message thread: program change, MIDI learn, wave-set GC
    void handleNoteOn(juce::MidiKeyboardState*, int channel, int note, float velocity) override;
    void handleNoteOff(juce::MidiKeyboardState*, int channel, int note, float velocity) override;

    ParamSnapshot snapshot_; // after apvts: resolves its parameter pointers from it
    Engine engine_;
    PresetManager presets_;
    Settings settings_;
    MidiLearn midiLearn_;
    std::atomic<int> pendingProgram_ { -1 };
    juce::MidiKeyboardState keyboardState_;
    UiMidiQueue uiMidi_;
    std::bitset<16 * 128> uiNoteAccepted_;  // message thread: note-ons that went into the queue
    std::bitset<16 * 128> uiNoteSounding_;  // audio thread: UI note-ons delivered to the engine
    std::atomic<int> uiDiscardCount_ { 0 }; // backlog to drop at the next block (prepare / release)
    bool releaseUiNotes_ = false;           // audio thread: note-offs owed after a discard
    bool wasBypassed_ = false;              // audio thread: processBlockBypassed ran since the last processBlock
    std::bitset<16> sustainReleased_;       // audio thread: sustain-off sent since CC 64 became learned
    std::atomic<int> uiBend_ { 8192 }, uiModWheel_ { 0 };
    int sentBend_ = 8192, sentModWheel_ = 0; // audio thread: last values emitted
    juce::MidiBuffer merged_; // UI MIDI + host MIDI; storage reserved up front, reused every block
    std::atomic<float> hostBend_ { 0.0f }, hostModWheel_ { 0.0f };
    std::atomic<uint32_t> hostWheelSerial_ { 0 };

    // Harmonic edit chain (see the threading summary). Guarded by editMutex_ (message thread and
    // builder thread only); lock order editMutex_ -> WaveBank's mutex.
    mutable std::mutex editMutex_;
    CustomWaveSet::Harmonics editHarmonics_ {};
    uint64_t editGeneration_ = 0;   // bank generation editHarmonics_ is based on / was published as
    bool editChainValid_ = false;
    bool buildRequested_ = false;   // editHarmonics_ has changes the builder has not taken yet
    bool builderScheduled_ = false; // a builder job is queued or running
    std::atomic<int> harmonicBuilds_ { 0 };
    std::atomic<bool> shuttingDown_ { false };
    juce::WaitableEvent builderWake_; // ends the builder's spacing wait early on shutdown
    juce::ThreadPool harmonicPool_ { juce::ThreadPoolOptions {}.withThreadName("RACso harmonic builder").withNumberOfThreads(1) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RacsoProcessor)
};

} // namespace racso
