#include "ui/popovers/ModMatrixPanel.h"

#include "dsp/Choices.h"
#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
namespace
{
constexpr int kHeaderH = 22, kRowH = 34, kNumW = 26, kComboW = 178, kArrowW = 30, kGap = 12, kFooterH = 24;
} // namespace

ModMatrixPanel::ModMatrixPanel(juce::AudioProcessorValueTreeState& apvts) : OverlayCard("MOD MATRIX", theme::neutral)
{
    for (int s = 0; s < kSlots; ++s)
    {
        auto& row = rows_[static_cast<size_t>(s)];
        row.src = std::make_unique<ParamCombo>(apvts, pid::mod(s + 1, "src"));
        row.dst = std::make_unique<ParamCombo>(apvts, pid::mod(s + 1, "dst"));
        row.amt = std::make_unique<ParamAmount>(apvts, pid::mod(s + 1, "amt"));
        addAndMakeVisible(*row.src);
        addAndMakeVisible(*row.dst);
        addAndMakeVisible(*row.amt);
        // ComboBoxAttachment notifies synchronously, so these also follow host / preset changes.
        row.src->onChange = [this, s] { refreshRow(s); };
        row.dst->onChange = [this, s] { refreshRow(s); };
        refreshRow(s);
    }
    setSize(kPrefW, kPrefH);
}

ModMatrixPanel::~ModMatrixPanel() = default;

bool ModMatrixPanel::isFxDestination(int dst)
{
    return dst == static_cast<int>(ModDst::ChorusMix) || dst == static_cast<int>(ModDst::DelayMix)
           || dst == static_cast<int>(ModDst::ReverbMix);
}

void ModMatrixPanel::refreshRow(int slot)
{
    auto& row = rows_[static_cast<size_t>(slot)];
    const int dst = row.dst->getSelectedItemIndex();
    const juce::String tip = isFxDestination(dst) ? juce::String(kFxTooltip) : juce::String();
    row.dst->setTooltip(tip);
    row.amt->slider().setTooltip(tip);
    row.amt->slider().setActive(row.src->getSelectedItemIndex() > 0 && dst > 0);
    repaint(rowBounds(slot));
}

juce::Rectangle<int> ModMatrixPanel::rowBounds(int slot) const
{
    const auto c = content();
    return { c.getX(), c.getY() + kHeaderH + slot * kRowH, c.getWidth(), kRowH };
}

void ModMatrixPanel::layoutContent()
{
    for (int s = 0; s < kSlots; ++s)
    {
        auto r = rowBounds(s).reduced(0, 6);
        r.removeFromLeft(kNumW);
        auto& row = rows_[static_cast<size_t>(s)];
        row.src->setBounds(r.removeFromLeft(kComboW));
        r.removeFromLeft(kArrowW);
        row.dst->setBounds(r.removeFromLeft(kComboW));
        r.removeFromLeft(kGap);
        row.amt->setBounds(r.reduced(0, 2));
    }
}

void ModMatrixPanel::paint(juce::Graphics& g)
{
    OverlayCard::paint(g);
    const auto c = content();

    // Column captions.
    g.setFont(theme::ui(11.0f).withExtraKerningFactor(0.12f));
    g.setColour(theme::textDim);
    const int y = c.getY();
    g.drawText("SOURCE", c.getX() + kNumW + 4, y, kComboW, kHeaderH, juce::Justification::centredLeft, false);
    g.drawText("DESTINATION", c.getX() + kNumW + kComboW + kArrowW + 4, y, kComboW, kHeaderH, juce::Justification::centredLeft, false);
    const int amtX = c.getX() + kNumW + 2 * kComboW + kArrowW + kGap;
    g.drawText("AMOUNT", amtX, y, c.getRight() - amtX, kHeaderH, juce::Justification::centredLeft, false);

    for (int s = 0; s < kSlots; ++s)
    {
        const auto r = rowBounds(s);
        if (s % 2 == 0)
        {
            g.setColour(juce::Colours::white.withAlpha(0.025f));
            g.fillRoundedRectangle(r.toFloat(), 3.0f);
        }
        const auto& row = rows_[static_cast<size_t>(s)];
        const bool active = row.src->getSelectedItemIndex() > 0 && row.dst->getSelectedItemIndex() > 0;
        g.setFont(theme::ui(13.0f));
        g.setColour(active ? theme::textMain : theme::textDim.withAlpha(0.7f));
        g.drawText(juce::String(s + 1), r.getX(), r.getY(), kNumW, r.getHeight(), juce::Justification::centred, false);

        // Arrow between source and destination.
        const float ax = static_cast<float>(r.getX() + kNumW + kComboW) + kArrowW * 0.5f;
        const float ay = static_cast<float>(r.getCentreY());
        juce::Path arrow;
        arrow.startNewSubPath(ax - 7.0f, ay);
        arrow.lineTo(ax + 5.0f, ay);
        arrow.startNewSubPath(ax + 1.0f, ay - 4.0f);
        arrow.lineTo(ax + 5.0f, ay);
        arrow.lineTo(ax + 1.0f, ay + 4.0f);
        g.setColour(active ? theme::textMain.withAlpha(0.8f) : theme::textDim.withAlpha(0.5f));
        g.strokePath(arrow, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Footer note.
    const auto footer = juce::Rectangle<int>(c.getX(), c.getBottom() - kFooterH, c.getWidth(), kFooterH);
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.fillRect(footer.getX(), footer.getY(), footer.getWidth(), 1);
    g.setFont(theme::ui(11.5f));
    g.setColour(theme::textDim);
    g.drawText("Chorus, Delay and Reverb Mix respond to global sources only. Double-click an amount to reset it.",
               footer.withTrimmedTop(4), juce::Justification::centredLeft, true);
}
} // namespace racso
