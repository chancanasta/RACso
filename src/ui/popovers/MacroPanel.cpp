#include "ui/popovers/MacroPanel.h"

#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
namespace
{
constexpr int kHeaderH = 40, kCellH = 58, kComboH = 24, kAmountH = 18, kColGap = 14;
} // namespace

MacroPanel::MacroPanel(juce::AudioProcessorValueTreeState& apvts) : OverlayCard("MACRO ASSIGNMENTS", theme::neutral), apvts_(apvts)
{
    for (int m = 0; m < kMacros; ++m)
    {
        apvts_.addParameterListener(pid::macro(m + 1), this);
        for (int k = 0; k < kAssignments; ++k)
        {
            auto& c = cell(m, k);
            c.dst = std::make_unique<ParamCombo>(apvts, pid::macroDst(m + 1, k + 1));
            c.amt = std::make_unique<ParamAmount>(apvts, pid::macroAmt(m + 1, k + 1));
            addAndMakeVisible(*c.dst);
            addAndMakeVisible(*c.amt);
            c.dst->onChange = [this, m, k] { refreshCell(m, k); };
            refreshCell(m, k);
        }
    }
    setSize(kPrefW, kPrefH);
}

MacroPanel::~MacroPanel()
{
    for (int m = 0; m < kMacros; ++m)
        apvts_.removeParameterListener(pid::macro(m + 1), this);
    cancelPendingUpdate();
}

void MacroPanel::refreshCell(int m, int k)
{
    auto& c = cell(m, k);
    c.amt->slider().setActive(c.dst->getSelectedItemIndex() > 0);
}

juce::Rectangle<int> MacroPanel::column(int m) const
{
    const auto c = content();
    const int w = (c.getWidth() - (kMacros - 1) * kColGap) / kMacros;
    return { c.getX() + m * (w + kColGap), c.getY(), w, c.getHeight() };
}

void MacroPanel::layoutContent()
{
    for (int m = 0; m < kMacros; ++m)
    {
        const auto col = column(m);
        for (int k = 0; k < kAssignments; ++k)
        {
            auto r = juce::Rectangle<int>(col.getX(), col.getY() + kHeaderH + k * kCellH, col.getWidth(), kCellH).reduced(8, 5);
            auto& c = cell(m, k);
            c.dst->setBounds(r.removeFromTop(kComboH));
            r.removeFromTop(5);
            c.amt->setBounds(r.removeFromTop(kAmountH));
        }
    }
}

void MacroPanel::paint(juce::Graphics& g)
{
    OverlayCard::paint(g);
    for (int m = 0; m < kMacros; ++m)
    {
        const auto col = column(m);
        g.setColour(juce::Colours::white.withAlpha(0.025f));
        g.fillRoundedRectangle(col.toFloat(), 4.0f);

        // Header: name and a small position bar for the macro knob.
        const auto header = col.withHeight(kHeaderH).reduced(8, 6);
        g.setFont(theme::ui(13.0f).withExtraKerningFactor(0.12f));
        g.setColour(theme::textMain);
        g.drawText("MACRO " + juce::String(m + 1), header.withHeight(16), juce::Justification::centredLeft, false);
        const auto* v = apvts_.getRawParameterValue(pid::macro(m + 1));
        const float pos = v != nullptr ? juce::jlimit(0.0f, 1.0f, v->load()) : 0.0f;
        g.setFont(theme::ui(11.0f));
        g.setColour(theme::textDim);
        g.drawText(juce::String(juce::roundToInt(pos * 100.0f)) + "%", header.withHeight(16), juce::Justification::centredRight, false);
        const auto bar = juce::Rectangle<float>(static_cast<float>(header.getX()), static_cast<float>(header.getY()) + 21.0f,
                                                static_cast<float>(header.getWidth()), 3.0f);
        g.setColour(juce::Colour(0xff0b0b0b));
        g.fillRoundedRectangle(bar, 1.5f);
        g.setColour(theme::neutral.withAlpha(0.8f));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * pos), 1.5f);

        // Hairlines between the assignments.
        for (int k = 1; k < kAssignments; ++k)
        {
            g.setColour(juce::Colours::white.withAlpha(0.05f));
            g.fillRect(col.getX() + 8, col.getY() + kHeaderH + k * kCellH, col.getWidth() - 16, 1);
        }
    }
}
} // namespace racso
