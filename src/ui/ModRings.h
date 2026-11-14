#pragma once

#include <array>
#include <functional>
#include <map>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/Choices.h"

namespace racso
{
// Keeps the knobs' modulation rings in step with the mod matrix and the macro assignments: a
// destination knob shows the summed static amount of every active matrix slot (source != None) and
// every macro assignment targeting it, clamped to [-1, 1].
//
// It listens to the 24 slot and 32 assignment parameters; a change (any thread, e.g. host
// automation) only triggers an AsyncUpdater, and the sums are recomputed on the message thread, so
// nothing polls per frame.
class ModRings final : public juce::AsyncUpdater, private juce::AudioProcessorValueTreeState::Listener
{
public:
    using Sums = std::array<float, static_cast<size_t>(ModDst::Count)>;

    // controls: parameter ID -> control (the editor's controlsById; only Knobs get a ring).
    ModRings(juce::AudioProcessorValueTreeState&, const std::map<juce::String, juce::Component*>& controls);
    ~ModRings() override;

    // The knob parameter a destination maps to; empty for destinations without a single knob
    // (oscillator pitch, amp level, pan, None).
    static juce::String paramFor(ModDst);
    static Sums sums(juce::AudioProcessorValueTreeState&);

    void handleAsyncUpdate() override; // recomputes and applies the rings

private:
    void parameterChanged(const juce::String&, float) override { triggerAsyncUpdate(); }

    juce::AudioProcessorValueTreeState& apvts_;
    const std::map<juce::String, juce::Component*>& controls_;
    juce::StringArray listened_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModRings)
};
} // namespace racso
