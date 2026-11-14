#pragma once

#include <array>
#include <atomic>
#include <functional>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/WaveBank.h"

namespace racso
{
// Small LCD-style scope showing one cycle of an oscillator's current waveform, computed the way
// the oscillator does it: the selected table (saw / triangle / sine from the WaveBank, pulse as the
// difference of two saw reads pw apart, or the custom slot from the bank's harmonic recipes), morphed
// by Shape towards the next table. A 30 Hz timer polls wave / shape / pw and the custom recipes and
// rebuilds the trace (and repaints) only when one of them changed. A click calls onClick (Task 15's
// harmonic editor).
class WaveDisplay : public juce::Component, private juce::Timer
{
public:
    static constexpr int kPoints = 128;

    WaveDisplay(WaveBank&, juce::AudioProcessorValueTreeState&, const juce::String& waveId, const juce::String& shapeId,
                const juce::String& pwId, juce::Colour accent);
    ~WaveDisplay() override;

    std::function<void()> onClick;

    // Polls the parameters now (the timer does this at 30 Hz); returns true if the trace changed.
    bool refresh();
    int rebuildCount() const noexcept { return rebuilds_; } // tests: traces built so far
    const std::array<float, kPoints>& samples() const noexcept { return samples_; }

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void timerCallback() override { refresh(); }
    void rebuild();
    void rebuildPath();

    WaveBank& bank_;
    std::atomic<float>* wave_ = nullptr;
    std::atomic<float>* shape_ = nullptr;
    std::atomic<float>* pw_ = nullptr;
    juce::Colour accent_;

    int lastWave_ = -1;
    float lastShape_ = -1.0f, lastPw_ = -1.0f;
    std::array<float, kCustomHarmonics> lastA_ {}, lastB_ {}; // recipes of the two custom tables in use
    std::array<float, kPoints> samples_ {};
    juce::Path trace_;
    int rebuilds_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveDisplay)
};
} // namespace racso
