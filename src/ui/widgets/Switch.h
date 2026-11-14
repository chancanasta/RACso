#pragma once

#include <functional>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace racso
{
// Multi-position selector: one LED + label per position, stacked vertically; click a row to select
// it. Bound to a choice parameter (one row per choice) or a bool parameter (a single on/off row
// labelled with the switch label). A bool switch less than 30 px tall is drawn compact: one row with
// the LED and the switch label. Rows shrink (down to 11 px) to fit the given height.
class Switch : public juce::Component
{
public:
    Switch(juce::Colour led, juce::String label);
    ~Switch() override;

    void attach(juce::AudioProcessorValueTreeState&, const juce::String& paramId);

    // Unbound use (or tests): explicit position labels.
    void setPositions(const juce::StringArray& labels);

    int numPositions() const noexcept { return positions_.size(); }
    int index() const noexcept { return index_; }
    void select(int index); // user selection: updates the parameter as one gesture

    std::function<void(const juce::String& name, const juce::String& value)> onTouch;
    std::function<void(int)> onChange;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;

private:
    void setIndexFromParam(float value);
    bool isToggle() const noexcept { return toggle_; }
    bool isCompact() const noexcept;
    juce::Rectangle<float> rowBounds(int row) const;

    juce::Colour led_;
    juce::String label_;
    juce::String touchName_;
    juce::StringArray positions_;
    bool toggle_ = false;
    int index_ = 0;
    std::unique_ptr<juce::ParameterAttachment> attachment_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Switch)
};
} // namespace racso
