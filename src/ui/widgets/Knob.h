#pragma once

#include <functional>
#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace racso
{
// Silver rotary knob (300 degree sweep) with a section-coloured pointer and its label below.
// Gestures: vertical drag (Shift = fine x0.1), double-click = parameter default, mouse wheel,
// right-click -> onContextMenu (no built-in menu). Every user change reports the parameter name
// and value text through onTouch (the editor routes it to the LCD).
class Knob : public juce::Slider
{
public:
    static constexpr float kDragPixels = 200.0f; // vertical pixels for the full range (coarse)
    static constexpr float kFineFactor = 0.1f;
    static constexpr int kLabelHeight = 16;      // reference pixels below the knob body

    Knob(juce::Colour pointer, juce::String label);
    ~Knob() override;

    // Binds to an APVTS parameter (SliderAttachment) and sets the double-click value to the
    // parameter's default. The touch name is the parameter's name.
    void attach(juce::AudioProcessorValueTreeState&, const juce::String& paramId);

    std::function<void(const juce::String& name, const juce::String& value)> onTouch;
    std::function<void()> onContextMenu;

    // Bipolar modulation depth in [-1, 1] (fraction of the full range); 0 hides the ring.
    void setModulationAmount(float bipolar01);
    float modulationAmount() const noexcept { return modAmount_; }

    juce::Colour pointerColour() const noexcept { return pointer_; }
    const juce::String& label() const noexcept { return label_; }

    void paint(juce::Graphics&) override;
    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void touch();

    juce::Colour pointer_;
    juce::String label_;
    juce::String touchName_;
    float modAmount_ = 0.0f;
    float lastDragY_ = 0.0f;
    double dragProportion_ = 0.0; // accumulated unsnapped position, so stepped ranges still move
    bool dragging_ = false;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Knob)
};
} // namespace racso
