#include "ui/popovers/OverlayCard.h"

#include "ui/RacsoLookAndFeel.h"
#include "ui/Theme.h"

namespace racso
{
OverlayCard::OverlayCard(juce::String title, juce::Colour accent) : title_(std::move(title)), accent_(accent)
{
    setWantsKeyboardFocus(true);
    styleButton(closeButton_, accent_, true);
    closeButton_.onClick = [this] { close(); };
    addAndMakeVisible(closeButton_);
}

OverlayCard::~OverlayCard() = default;

void OverlayCard::styleButton(juce::TextButton& b, juce::Colour accent, bool accentText)
{
    b.setColour(juce::TextButton::buttonColourId, theme::buttonBg);
    b.setColour(juce::TextButton::buttonOnColourId, accent.withMultipliedSaturation(0.8f).darker(0.9f));
    b.setColour(juce::TextButton::textColourOffId, accentText ? accent : theme::textMain);
    b.setColour(juce::TextButton::textColourOnId, accent.brighter(0.4f));
    b.setWantsKeyboardFocus(false);
}

void OverlayCard::close()
{
    if (onClose)
        onClose(); // may delete this
}

juce::Rectangle<int> OverlayCard::content() const
{
    return getLocalBounds().withTrimmedTop(kTitleH).reduced(kPad, 0).withTrimmedBottom(kPad);
}

void OverlayCard::resized()
{
    closeButton_.setBounds(getWidth() - kPad - 60, 5, 60, 17);
    layoutContent();
}

void OverlayCard::paint(juce::Graphics& g)
{
    RacsoLookAndFeel::drawSectionFrame(g, getLocalBounds().toFloat(), title_, accent_, static_cast<float>(closeButton_.getX() - 10));
}

bool OverlayCard::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        close(); // may delete this
        return true;
    }
    return false;
}
} // namespace racso
