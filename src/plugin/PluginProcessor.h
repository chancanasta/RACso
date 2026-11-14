#pragma once

#include <atomic>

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
class RacsoProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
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

    juce::AudioProcessorValueTreeState apvts;

private:
    void timerCallback() override; // message thread: pending program change + wave-set GC

    ParamSnapshot snapshot_; // after apvts: resolves its parameter pointers from it
    Engine engine_;
    PresetManager presets_;
    std::atomic<int> pendingProgram_ { -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RacsoProcessor)
};

} // namespace racso
