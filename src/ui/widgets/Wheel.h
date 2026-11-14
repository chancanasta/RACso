#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace racso
{
// Performance wheel, dragged vertically. Pitch: value in [-1, 1], springs back to 0 on release.
// Mod: value in [0, 1], stays where it is left.
class Wheel : public juce::Component
{
public:
    enum class Kind { Pitch, Mod };
    static constexpr float kTravelPixels = 100.0f; // drag distance for the full range

    explicit Wheel(Kind);

    Kind kind() const noexcept { return kind_; }
    float value() const noexcept { return value_; }
    void setValue(float v, juce::NotificationType = juce::sendNotificationSync);

    std::function<void(float)> onChange;

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    float minValue() const noexcept { return kind_ == Kind::Pitch ? -1.0f : 0.0f; }

    Kind kind_;
    float value_ = 0.0f;
    float valueOnMouseDown_ = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Wheel)
};
} // namespace racso
