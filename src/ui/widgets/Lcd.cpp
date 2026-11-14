#include "ui/widgets/Lcd.h"

#include "ui/Theme.h"

namespace racso
{
Lcd::Lcd()
{
    setOpaque(false);
    showPatch({}, -1);
}

void Lcd::showPatch(const juce::String& name, int index, const juce::String& detail)
{
    const auto number = index >= 0 ? "P" + juce::String(index + 1).paddedLeft('0', 2) : juce::String("---");
    patchLine1_ = number + "  " + (name.isNotEmpty() ? name.toUpperCase() : juce::String("UNTITLED"));
    patchLine2_ = detail.toUpperCase();
    if (!showingValue_)
        repaint();
}

void Lcd::showValue(const juce::String& name, const juce::String& value)
{
    valueName_ = name;
    valueText_ = value;
    showingValue_ = true;
    startTimer(revertDelayMs()); // restarts: the patch returns 1.5 s after the last touch
    repaint();
}

void Lcd::revertNow()
{
    stopTimer();
    if (showingValue_)
    {
        showingValue_ = false;
        repaint();
    }
}

void Lcd::timerCallback() { revertNow(); }

void Lcd::setBanner(const juce::String& line1, const juce::String& line2)
{
    if (banner_ && line1 == bannerLine1_ && line2 == bannerLine2_)
        return;
    bannerLine1_ = line1;
    bannerLine2_ = line2;
    banner_ = true;
    repaint();
}

void Lcd::clearBanner()
{
    if (!banner_)
        return;
    banner_ = false;
    repaint();
}

void Lcd::mouseUp(const juce::MouseEvent& e)
{
    if (onClick && !e.mods.isPopupMenu() && getLocalBounds().contains(e.getPosition()))
        onClick();
}

juce::String Lcd::line(int row) const
{
    if (banner_)
        return row == 0 ? bannerLine1_ : bannerLine2_;
    if (showingValue_)
        return row == 0 ? valueName_ : valueText_;
    return row == 0 ? patchLine1_ : patchLine2_;
}

void Lcd::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    constexpr float corner = 4.0f;

    // Bezel, then the glass with a faint inner shadow and top reflection.
    g.setColour(juce::Colour(0xff060606));
    g.fillRoundedRectangle(b, corner + 1.0f);
    const auto glass = b.reduced(2.0f);
    juce::ColourGradient bg(theme::lcdBg.brighter(0.08f), glass.getX(), glass.getY(), theme::lcdBg.darker(0.25f), glass.getX(),
                            glass.getBottom(), false);
    g.setGradientFill(bg);
    g.fillRoundedRectangle(glass, corner);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.drawRoundedRectangle(glass.reduced(0.5f), corner, 1.0f);

    const auto text = glass.reduced(10.0f, 3.0f);
    const float rowH = text.getHeight() * 0.5f;
    const auto row0 = text.withHeight(rowH);
    const auto row1 = row0.translated(0.0f, rowH);

    if (line(1).isEmpty()) // single line: centred vertically, a little larger
    {
        g.setFont(theme::mono(rowH * 1.1f));
        g.setColour(theme::lcdText);
        g.drawText(line(0), text, juce::Justification::centredLeft, true);
        return;
    }

    g.setFont(theme::mono(rowH * 0.92f));
    g.setColour(theme::lcdText);
    g.drawText(line(0), row0, juce::Justification::centredLeft, true);
    g.setColour(showingValue_ || banner_ ? theme::lcdText : theme::lcdText.withAlpha(0.6f));
    g.drawText(line(1), row1, juce::Justification::centredLeft, true);
}
} // namespace racso
