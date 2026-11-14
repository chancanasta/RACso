#include "ui/popovers/ModControls.h"

#include "ui/Theme.h"

namespace racso
{
AmountSlider::AmountSlider()
{
    setSliderStyle(juce::Slider::LinearBar);
    setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    setRange(-1.0, 1.0, 0.0);
    setDoubleClickReturnValue(true, 0.0);
    setVelocityBasedMode(false);
    setPopupMenuEnabled(false);
    setWantsKeyboardFocus(false);
}

void AmountSlider::setActive(bool active)
{
    if (active != active_)
    {
        active_ = active;
        repaint();
    }
}

void AmountSlider::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced(0.5f);
    constexpr float corner = 3.0f;
    g.setColour(juce::Colour(0xff0b0b0b));
    g.fillRoundedRectangle(b, corner);
    g.setColour(theme::buttonEdge.withAlpha(0.8f));
    g.drawRoundedRectangle(b, corner, 1.0f);

    const auto inner = b.reduced(2.0f);
    const float centre = inner.getCentreX();
    const float v = static_cast<float>(juce::jlimit(-1.0, 1.0, getValue()));
    const float x = centre + v * inner.getWidth() * 0.5f;
    if (std::abs(v) > 1.0e-4f)
    {
        g.setColour((v >= 0.0f ? theme::lfo : theme::env).withAlpha(active_ ? 0.8f : 0.28f));
        g.fillRoundedRectangle(juce::Rectangle<float>(juce::jmin(centre, x), inner.getY(), std::abs(x - centre), inner.getHeight()), 2.0f);
    }
    // Centre tick.
    g.setColour(juce::Colours::white.withAlpha(0.25f));
    g.fillRect(juce::Rectangle<float>(centre - 0.5f, b.getY() + 1.0f, 1.0f, b.getHeight() - 2.0f));

    const int pct = juce::roundToInt(v * 100.0f);
    g.setFont(theme::ui(juce::jmin(12.0f, b.getHeight() * 0.7f)));
    g.setColour(active_ ? theme::textMain : theme::textDim.withAlpha(0.7f));
    g.drawText((pct > 0 ? "+" : "") + juce::String(pct), b.reduced(6.0f, 0.0f), juce::Justification::centredRight, false);
}

ParamCombo::ParamCombo(juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId)
{
    auto* param = dynamic_cast<juce::AudioParameterChoice*>(apvts.getParameter(paramId));
    jassert(param != nullptr);
    if (param != nullptr)
    {
        addItemList(param->choices, 1); // item IDs 1..N in index order, as ComboBoxAttachment expects
        setTitle(param->getName(64));
    }
    setWantsKeyboardFocus(false);
    attachment_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(apvts, paramId, *this);
}

ParamCombo::~ParamCombo() = default;

ParamAmount::ParamAmount(juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId)
{
    addAndMakeVisible(slider_);
    attachment_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, paramId, slider_);
    slider_.setDoubleClickReturnValue(true, 0.0); // after the attachment installed the range
    if (auto* p = apvts.getParameter(paramId))
        slider_.setTitle(p->getName(64));
}

ParamAmount::~ParamAmount() = default;
} // namespace racso
