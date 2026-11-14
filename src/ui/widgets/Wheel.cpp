#include "ui/widgets/Wheel.h"

#include "ui/Theme.h"

namespace racso
{
Wheel::Wheel(Kind kind) : kind_(kind)
{
    setName(kind == Kind::Pitch ? "Pitch Wheel" : "Mod Wheel");
    setTitle(getName());
}

void Wheel::setValue(float v, juce::NotificationType notification)
{
    const float clamped = juce::jlimit(minValue(), 1.0f, v);
    if (juce::approximatelyEqual(clamped, value_))
        return;
    value_ = clamped;
    repaint();
    if (notification != juce::dontSendNotification && onChange)
        onChange(value_);
}

void Wheel::mouseDown(const juce::MouseEvent&) { valueOnMouseDown_ = value_; }

void Wheel::mouseDrag(const juce::MouseEvent& e)
{
    const float range = 1.0f - minValue();
    const float dy = static_cast<float>(e.getMouseDownY()) - e.position.y;
    setValue(valueOnMouseDown_ + dy / kTravelPixels * range);
}

void Wheel::mouseUp(const juce::MouseEvent&)
{
    if (kind_ == Kind::Pitch)
        setValue(0.0f);
}

void Wheel::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();

    // Recessed slot.
    g.setColour(juce::Colour(0xff050505));
    g.fillRoundedRectangle(b, 4.0f);

    // The wheel: a cylinder seen side-on (dark at the ends, lit in the middle).
    const auto w = b.reduced(3.0f, 4.0f);
    juce::ColourGradient body(juce::Colour(0xff111213), 0.0f, w.getY(), juce::Colour(0xff111213), 0.0f, w.getBottom(), false);
    body.addColour(0.5, juce::Colour(0xff3d4044));
    g.setGradientFill(body);
    g.fillRoundedRectangle(w, 3.0f);

    // Ridges that roll with the value.
    const float travel = (value_ - minValue()) / (1.0f - minValue()); // 0..1
    const float pitch = 9.0f;
    const float offset = std::fmod(travel * kTravelPixels, pitch);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    for (float y = w.getY() + offset; y < w.getBottom(); y += pitch)
        g.fillRect(juce::Rectangle<float>(w.getX() + 2.0f, y, w.getWidth() - 4.0f, 1.2f));

    // Position marker.
    const float markerY = w.getBottom() - 6.0f - travel * (w.getHeight() - 12.0f);
    g.setColour(theme::neutral);
    g.fillRoundedRectangle(juce::Rectangle<float>(w.getX() + 2.0f, markerY - 1.5f, w.getWidth() - 4.0f, 3.0f), 1.5f);
}
} // namespace racso
