#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace racso
{
// Vector-only look: silver knobs, dark rounded buttons, Varela Round as the default UI face.
class RacsoLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RacsoLookAndFeel();

    juce::Slider::SliderLayout getSliderLayout(juce::Slider&) override;
    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                          float startAngle, float endAngle, juce::Slider&) override;

    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour& background,
                              bool highlighted, bool down) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;

    juce::Font getPopupMenuFont() override;

    juce::Font getComboBoxFont(juce::ComboBox&) override;
    void drawComboBox(juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY, int buttonW,
                      int buttonH, juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;

    // Shared drawing helpers (also used by the editor for the panel chrome).
    // ruleRight: where the hairline after the title ends (< 0: the frame's right inset).
    static void drawSectionFrame(juce::Graphics&, juce::Rectangle<float> bounds, const juce::String& title,
                                 juce::Colour accent, float ruleRight = -1.0f);
    static void drawCheek(juce::Graphics&, juce::Rectangle<float> bounds, bool leftSide);
};
} // namespace racso
