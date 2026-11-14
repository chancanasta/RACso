#include "ui/widgets/Stepper.h"

#include "ui/Theme.h"

namespace racso
{
Stepper::Stepper(juce::Colour accent, juce::String caption) : accent_(accent), caption_(std::move(caption))
{
    setName(caption_);
    setTitle(caption_);
    setRepaintsOnMouseActivity(true);
}

Stepper::~Stepper() = default;

void Stepper::attach(juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId)
{
    param_ = apvts.getParameter(paramId);
    jassert(param_ != nullptr);
    if (param_ == nullptr)
        return;

    attachment_.reset();
    const auto& range = param_->getNormalisableRange();
    isChoice_ = dynamic_cast<juce::AudioParameterChoice*>(param_) != nullptr;
    minValue_ = juce::roundToInt(range.start);
    numValues_ = juce::jmax(1, juce::roundToInt(range.end) - minValue_ + 1);
    touchName_ = param_->getName(64);
    setTitle(touchName_);
    attachment_ = std::make_unique<juce::ParameterAttachment>(*param_, [this](float v) { setFromParam(v); });
    attachment_->sendInitialUpdate();
}

void Stepper::setFromParam(float denormalised)
{
    const int i = juce::jlimit(0, numValues_ - 1, juce::roundToInt(denormalised) - minValue_);
    if (i != index_)
    {
        index_ = i;
        repaint();
    }
}

juce::String Stepper::valueText() const { return textFor(index_); }

juce::String Stepper::textFor(int index) const
{
    if (param_ == nullptr)
        return {};
    const int value = minValue_ + index;
    if (isChoice_)
        return param_->getText(param_->convertTo0to1(static_cast<float>(value)), 32);

    auto text = juce::String(value);
    if (minValue_ < 0 && value > 0)
        text = "+" + text;
    const auto unit = param_->getLabel();
    // No unit when the caption already names it ("OCT", "OCTAVE") or sits inside the box.
    const bool showUnit = unit.isNotEmpty() && !inlineCaption() && !caption_.containsIgnoreCase(unit);
    return showUnit ? text + " " + unit.toUpperCase() : text;
}

void Stepper::select(int index)
{
    const int i = juce::jlimit(0, numValues_ - 1, index);
    if (attachment_ != nullptr)
        attachment_->setValueAsCompleteGesture(static_cast<float>(minValue_ + i)); // calls back setFromParam
    else
        setFromParam(static_cast<float>(minValue_ + i));
    if (onTouch)
        onTouch(touchName_.isNotEmpty() ? touchName_ : caption_, valueText());
}

void Stepper::step(int delta)
{
    int i = index_ + delta;
    if (isChoice_) // choices wrap; numbers stop at the ends
        i = ((i % numValues_) + numValues_) % numValues_;
    select(i);
}

juce::Rectangle<float> Stepper::boxBounds() const
{
    auto b = getLocalBounds().toFloat();
    if (inlineCaption())
        return b;
    b.removeFromBottom(static_cast<float>(kLabelHeight));
    constexpr float boxH = 20.0f;
    return b.withSizeKeepingCentre(b.getWidth(), juce::jmin(boxH, b.getHeight()));
}

void Stepper::mouseDown(const juce::MouseEvent& e)
{
    if (!isEnabled() || param_ == nullptr || e.mods.isPopupMenu())
        return;
    const auto box = boxBounds();
    if (e.position.x < box.getX() + kArrowW + 2.0f)
        step(-1);
    else if (e.position.x > box.getRight() - kArrowW - 2.0f)
        step(1);
    else
        showMenu();
}

void Stepper::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    wheelAccum_ += wheel.deltaY * (wheel.isReversed ? -1.0f : 1.0f);
    if (std::abs(wheelAccum_) >= 0.1f)
    {
        step(wheelAccum_ > 0.0f ? 1 : -1);
        wheelAccum_ = 0.0f;
    }
}

void Stepper::showMenu()
{
    juce::PopupMenu menu;
    for (int i = 0; i < numValues_; ++i)
        menu.addItem(i + 1, textFor(i), true, i == index_);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMinimumWidth(getWidth()),
                       [safe = juce::Component::SafePointer<Stepper>(this)](int result)
                       {
                           if (safe != nullptr && result > 0)
                               safe->select(result - 1);
                       });
}

void Stepper::paint(juce::Graphics& g)
{
    const auto box = boxBounds();
    const bool hover = isMouseOver(true);

    // Recessed LCD box.
    g.setColour(juce::Colour(0xff060606));
    g.fillRoundedRectangle(box, 3.5f);
    const auto glass = box.reduced(1.0f);
    juce::ColourGradient bg(theme::lcdBg.brighter(hover ? 0.18f : 0.08f), 0.0f, glass.getY(), theme::lcdBg.darker(0.3f), 0.0f,
                            glass.getBottom(), false);
    g.setGradientFill(bg);
    g.fillRoundedRectangle(glass, 3.0f);
    if (hover && isEnabled())
    {
        g.setColour(accent_.withAlpha(0.45f));
        g.drawRoundedRectangle(glass, 3.0f, 1.0f);
    }

    // Arrows.
    const auto tri = [&](float cx, bool left)
    {
        const float cy = glass.getCentreY(), s = 3.0f;
        juce::Path p;
        if (left)
            p.addTriangle(cx - s, cy, cx + s * 0.8f, cy - s, cx + s * 0.8f, cy + s);
        else
            p.addTriangle(cx + s, cy, cx - s * 0.8f, cy - s, cx - s * 0.8f, cy + s);
        g.fillPath(p);
    };
    g.setColour(theme::lcdText.withAlpha(isEnabled() ? 0.55f : 0.25f));
    tri(glass.getX() + kArrowW * 0.5f + 1.0f, true);
    tri(glass.getRight() - kArrowW * 0.5f - 1.0f, false);

    auto text = glass.reduced(static_cast<float>(kArrowW) + 1.0f, 0.0f);
    const float fontH = juce::jmin(12.0f, glass.getHeight() - 5.0f);
    if (inlineCaption() && caption_.isNotEmpty())
    {
        const auto capFont = theme::ui(fontH - 1.0f).withExtraKerningFactor(0.06f);
        g.setFont(capFont);
        g.setColour(theme::lcdText.withAlpha(0.55f));
        const float capW = juce::GlyphArrangement::getStringWidth(capFont, caption_) + 5.0f;
        g.drawText(caption_, text.removeFromLeft(capW), juce::Justification::centredLeft, false);
    }

    g.setFont(theme::mono(fontH));
    g.setColour(isEnabled() ? theme::lcdText : theme::lcdText.withAlpha(0.4f));
    g.drawFittedText(valueText(), text.toNearestInt(), inlineCaption() ? juce::Justification::centredRight : juce::Justification::centred,
                     1, 0.7f);

    if (!inlineCaption())
    {
        const auto labelArea = getLocalBounds().removeFromBottom(kLabelHeight).toFloat();
        g.setFont(theme::ui(11.5f).withExtraKerningFactor(0.06f));
        g.setColour(isEnabled() ? theme::textMain : theme::textDim);
        g.drawText(caption_, labelArea, juce::Justification::centred, false);
    }
}
} // namespace racso
