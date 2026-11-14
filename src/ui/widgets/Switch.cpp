#include "ui/widgets/Switch.h"

#include "ui/Theme.h"

namespace racso
{
namespace
{
constexpr float kRowH = 15.0f;   // reference pixels per position
constexpr float kTitleH = 15.0f; // switch label above the rows
} // namespace

Switch::Switch(juce::Colour led, juce::String label) : led_(led), label_(std::move(label))
{
    setName(label_);
    setTitle(label_);
    setRepaintsOnMouseActivity(false);
}

Switch::~Switch() = default;

void Switch::attach(juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId)
{
    auto* param = apvts.getParameter(paramId);
    jassert(param != nullptr);
    if (param == nullptr)
        return;

    attachment_.reset();
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(param))
    {
        toggle_ = false;
        positions_ = choice->choices;
    }
    else
    {
        jassert(dynamic_cast<juce::AudioParameterBool*>(param) != nullptr);
        toggle_ = true;
        positions_ = { "OFF", "ON" };
    }
    touchName_ = param->getName(64);
    setTitle(touchName_);
    attachment_ = std::make_unique<juce::ParameterAttachment>(*param, [this](float v) { setIndexFromParam(v); });
    attachment_->sendInitialUpdate();
}

void Switch::setPositions(const juce::StringArray& labels)
{
    positions_ = labels;
    toggle_ = false;
    index_ = juce::jlimit(0, juce::jmax(0, positions_.size() - 1), index_);
    repaint();
}

void Switch::setIndexFromParam(float value)
{
    const int i = juce::jlimit(0, juce::jmax(0, positions_.size() - 1), juce::roundToInt(value));
    if (i != index_)
    {
        index_ = i;
        repaint();
        if (onChange)
            onChange(index_);
    }
}

void Switch::select(int index)
{
    const int i = juce::jlimit(0, juce::jmax(0, positions_.size() - 1), index);
    if (attachment_ != nullptr)
        attachment_->setValueAsCompleteGesture(static_cast<float>(i)); // calls back setIndexFromParam
    else
        setIndexFromParam(static_cast<float>(i));

    if (onTouch && positions_.size() > 0)
        onTouch(touchName_.isNotEmpty() ? touchName_ : label_, positions_[index_]);
}

bool Switch::isCompact() const noexcept
{
    return isToggle() && static_cast<float>(getHeight()) < kTitleH + kRowH;
}

juce::Rectangle<float> Switch::rowBounds(int row) const
{
    const auto b = getLocalBounds().toFloat().withTrimmedTop(kTitleH);
    // Rows shrink (down to 11 px) when the switch is given less height than 15 px per position.
    const float rowH = juce::jlimit(11.0f, kRowH, b.getHeight() / static_cast<float>(juce::jmax(1, positions_.size())));
    return { b.getX(), b.getY() + rowH * static_cast<float>(row), b.getWidth(), rowH };
}

void Switch::mouseDown(const juce::MouseEvent& e)
{
    if (!isEnabled() || positions_.isEmpty() || e.mods.isPopupMenu())
        return;

    if (isToggle())
    {
        select(index_ == 0 ? 1 : 0);
        return;
    }
    for (int row = 0; row < positions_.size(); ++row)
        if (rowBounds(row).contains(e.position))
        {
            select(row);
            return;
        }
}

void Switch::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setFont(theme::ui(11.5f).withExtraKerningFactor(0.06f));
    if (!isCompact())
    {
        g.setColour(theme::textMain);
        g.drawText(label_, b.withHeight(kTitleH), juce::Justification::centredLeft, false);
    }

    const auto drawLed = [&](juce::Rectangle<float> row, bool on)
    {
        const auto ledBounds = juce::Rectangle<float>(7.0f, 7.0f).withCentre({ row.getX() + 5.0f, row.getCentreY() });
        if (on)
        {
            g.setColour(led_.withAlpha(0.25f));
            g.fillEllipse(ledBounds.expanded(3.0f));
            juce::ColourGradient lit(led_.brighter(0.6f), ledBounds.getCentreX() - 1.0f, ledBounds.getCentreY() - 1.0f, led_,
                                     ledBounds.getRight(), ledBounds.getBottom(), true);
            g.setGradientFill(lit);
        }
        else
        {
            g.setColour(juce::Colour(0xff0d0d0d));
        }
        g.fillEllipse(ledBounds);
        g.setColour(juce::Colours::black.withAlpha(0.7f));
        g.drawEllipse(ledBounds, 0.8f);
    };

    if (isCompact()) // single row: LED + label, the whole switch toggles
    {
        const auto row = getLocalBounds().toFloat();
        drawLed(row, index_ == 1);
        g.setFont(theme::ui(10.5f).withExtraKerningFactor(0.06f));
        g.setColour(index_ == 1 ? theme::textMain : theme::textDim);
        g.drawText(label_, row.withTrimmedLeft(14.0f), juce::Justification::centredLeft, false);
        return;
    }

    if (isToggle())
    {
        const auto row = rowBounds(0);
        drawLed(row, index_ == 1);
        g.setColour(index_ == 1 ? theme::textMain : theme::textDim);
        g.drawText("ON", row.withTrimmedLeft(14.0f), juce::Justification::centredLeft, false);
        return;
    }

    for (int i = 0; i < positions_.size(); ++i)
    {
        const auto row = rowBounds(i);
        drawLed(row, i == index_);
        g.setColour(i == index_ ? theme::textMain : theme::textDim);
        g.drawText(positions_[i], row.withTrimmedLeft(14.0f), juce::Justification::centredLeft, true);
    }
}
} // namespace racso
