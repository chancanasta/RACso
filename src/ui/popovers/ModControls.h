#pragma once

#include <memory>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace racso
{
// Bipolar amount bar for modulation depths (-1 .. 1, shown as -100 .. +100): fills from the centre
// (green for positive, red for negative, as on the MOD MATRIX summary), drag horizontally,
// double-click returns to 0. Dimmed while the row it belongs to is inactive.
class AmountSlider final : public juce::Slider
{
public:
    AmountSlider();
    void setActive(bool active);
    bool isActive() const noexcept { return active_; }
    void paint(juce::Graphics&) override;

private:
    bool active_ = true;
};

// A combo bound to a choice parameter (items = the parameter's choices, in index order).
class ParamCombo final : public juce::ComboBox
{
public:
    ParamCombo(juce::AudioProcessorValueTreeState&, const juce::String& paramId);
    ~ParamCombo() override;

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment_;
};

// An AmountSlider bound to a float parameter (-1 .. 1).
class ParamAmount final : public juce::Component
{
public:
    ParamAmount(juce::AudioProcessorValueTreeState&, const juce::String& paramId);
    ~ParamAmount() override;
    AmountSlider& slider() noexcept { return slider_; }
    void resized() override { slider_.setBounds(getLocalBounds()); }

private:
    AmountSlider slider_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment_;
};
} // namespace racso
