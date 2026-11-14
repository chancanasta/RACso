#pragma once

#include <functional>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace racso
{
// LCD-style value box for stepped parameters with many values (choice or int parameters):
// small arrows at both ends step down / up (wrapping for choices), a click in the middle opens a
// menu of every value, and the mouse wheel steps. Laid out like a Knob when it is tall enough
// (box on top, caption in a kLabelHeight strip below); a stepper less than 30 px tall draws the
// caption dimmed inside the box, to the left of the value.
class Stepper : public juce::Component
{
public:
    static constexpr int kLabelHeight = 16;
    static constexpr int kArrowW = 12;

    Stepper(juce::Colour accent, juce::String caption);
    ~Stepper() override;

    void attach(juce::AudioProcessorValueTreeState&, const juce::String& paramId);

    int index() const noexcept { return index_; } // 0 .. numValues() - 1
    int numValues() const noexcept { return numValues_; }
    void select(int index);                       // user selection: one gesture + onTouch
    void step(int delta);
    juce::String valueText() const;               // what the box shows

    std::function<void(const juce::String& name, const juce::String& value)> onTouch;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    bool inlineCaption() const noexcept { return getHeight() < 30; }
    juce::Rectangle<float> boxBounds() const;
    juce::String textFor(int index) const;
    void setFromParam(float denormalised);
    void showMenu();

    juce::Colour accent_;
    juce::String caption_, touchName_;
    juce::RangedAudioParameter* param_ = nullptr;
    bool isChoice_ = false;
    int minValue_ = 0, numValues_ = 1, index_ = 0;
    float wheelAccum_ = 0.0f;
    std::unique_ptr<juce::ParameterAttachment> attachment_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Stepper)
};
} // namespace racso
