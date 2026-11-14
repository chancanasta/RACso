#include "ui/widgets/Knob.h"

#include "ui/Theme.h"

namespace racso
{
Knob::Knob(juce::Colour pointer, juce::String label) : pointer_(pointer), label_(std::move(label))
{
    setSliderStyle(juce::Slider::RotaryVerticalDrag);
    setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    // 300 degree sweep, symmetric about 12 o'clock (JUCE measures clockwise from the top).
    setRotaryParameters(juce::degreesToRadians(210.0f), juce::degreesToRadians(510.0f), true);
    setColour(juce::Slider::rotarySliderFillColourId, pointer_);
    setPopupMenuEnabled(false);
    setScrollWheelEnabled(true);
    setVelocityBasedMode(false);
    setName(label_);
    setTitle(label_);
}

Knob::~Knob() = default;

void Knob::attach(juce::AudioProcessorValueTreeState& apvts, const juce::String& paramId)
{
    auto* param = apvts.getParameter(paramId);
    jassert(param != nullptr);
    attachment_.reset();
    attachment_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(apvts, paramId, *this);
    if (param != nullptr)
    {
        // After the attachment has installed the parameter's range.
        setDoubleClickReturnValue(true, param->convertFrom0to1(param->getDefaultValue()));
        touchName_ = param->getName(64);
        setTitle(touchName_);
    }
}

void Knob::setModulationAmount(float bipolar01)
{
    const float v = juce::jlimit(-1.0f, 1.0f, bipolar01);
    if (!juce::approximatelyEqual(v, modAmount_))
    {
        modAmount_ = v;
        repaint();
    }
}

void Knob::touch()
{
    if (onTouch)
        onTouch(touchName_.isNotEmpty() ? touchName_ : label_, getTextFromValue(getValue()));
}

void Knob::lookAndFeelChanged()
{
    juce::Slider::lookAndFeelChanged();
    resized(); // re-query the slider layout (knob body above the label) from the new look-and-feel
}

void Knob::parentHierarchyChanged()
{
    juce::Slider::parentHierarchyChanged();
    resized(); // the inherited look-and-feel may have changed without a lookAndFeelChanged() call
}

void Knob::paint(juce::Graphics& g)
{
    juce::Slider::paint(g); // knob body via RacsoLookAndFeel::drawRotarySlider

    const auto labelArea = getLocalBounds().removeFromBottom(kLabelHeight).toFloat();
    auto font = theme::ui(11.5f).withExtraKerningFactor(0.06f);
    const float textW = juce::GlyphArrangement::getStringWidth(font, label_);
    if (textW > labelArea.getWidth() - 2.0f && textW > 0.0f) // shrink long labels to fit narrow knobs
        font = font.withHeight(juce::jmax(8.5f, 11.5f * (labelArea.getWidth() - 2.0f) / textW));
    g.setFont(font);
    g.setColour(isEnabled() ? theme::textMain : theme::textDim);
    g.drawText(label_, labelArea, juce::Justification::centred, false);
}

void Knob::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (onContextMenu)
            onContextMenu();
        return;
    }
    if (!isEnabled())
        return;

    dragging_ = true;
    lastDragY_ = e.position.y;
    dragProportion_ = valueToProportionOfLength(getValue());
    juce::Slider::mouseDown(e); // begins the host gesture (no value change: zero drag distance)
    touch();
}

void Knob::mouseDrag(const juce::MouseEvent& e)
{
    if (!dragging_)
        return;

    // Incremental, so pressing or releasing Shift mid-drag never makes the value jump.
    const float dy = lastDragY_ - e.position.y;
    lastDragY_ = e.position.y;
    const float factor = e.mods.isShiftDown() ? kFineFactor : 1.0f;
    dragProportion_ = juce::jlimit(0.0, 1.0, dragProportion_ + static_cast<double>(dy * factor / kDragPixels));
    setValue(proportionOfLengthToValue(dragProportion_), juce::sendNotificationSync);
    touch();
}

void Knob::mouseUp(const juce::MouseEvent& e)
{
    if (!dragging_)
        return;
    dragging_ = false;
    juce::Slider::mouseUp(e); // ends the host gesture
}

void Knob::mouseDoubleClick(const juce::MouseEvent& e)
{
    juce::Slider::mouseDoubleClick(e); // resets to the double-click value as one gesture
    touch();
}

void Knob::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    auto w = wheel;
    if (e.mods.isShiftDown())
    {
        w.deltaX *= kFineFactor;
        w.deltaY *= kFineFactor;
    }
    juce::Slider::mouseWheelMove(e, w);
    touch();
}
} // namespace racso
