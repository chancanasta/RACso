#include "ui/sections/MacroSection.h"

#include "dsp/Params.h"
#include "ui/Theme.h"
#include "ui/sections/ModSection.h"

namespace racso
{
MacroSection::MacroSection(UiContext& ctx) : SectionBase("MACROS", theme::neutral)
{
    for (int m = 0; m < kMacros; ++m)
    {
        knobs_[static_cast<size_t>(m)] = &addKnob(ctx, pid::macro(m + 1), "MACRO " + juce::String(m + 1));
        for (int k = 0; k < kAssignments; ++k)
        {
            auto& a = assign_[static_cast<size_t>(m)][static_cast<size_t>(k)];
            a.dst = ctx.apvts.getRawParameterValue(pid::macroDst(m + 1, k + 1));
            a.amt = ctx.apvts.getRawParameterValue(pid::macroAmt(m + 1, k + 1));
            jassert(a.dst != nullptr && a.amt != nullptr);
        }
    }
    poll();
    startTimerHz(10);
}

MacroSection::~MacroSection() { stopTimer(); }

bool MacroSection::poll()
{
    bool changed = false;
    for (auto& macro : assign_)
        for (auto& a : macro)
        {
            if (a.dst == nullptr || a.amt == nullptr)
                continue;
            const int dst = juce::roundToInt(a.dst->load());
            const float amt = a.amt->load();
            if (dst != a.lastDst || !juce::approximatelyEqual(amt, a.lastAmt))
            {
                a.lastDst = dst;
                a.lastAmt = amt;
                changed = true;
            }
        }
    if (changed)
        repaint();
    return changed;
}

juce::StringArray MacroSection::summary(int macro) const
{
    juce::StringArray lines;
    for (const auto& a : assign_[static_cast<size_t>(macro)])
        if (a.lastDst > 0)
        {
            const int pct = juce::roundToInt(a.lastAmt * 100.0f);
            lines.add(shortModDestName(a.lastDst) + "  " + (pct > 0 ? "+" : "") + juce::String(pct));
        }
    if (lines.isEmpty())
        lines.add("not assigned");
    return lines;
}

juce::Rectangle<int> MacroSection::cell(int macro) const
{
    const auto c = content();
    const int w = c.getWidth() / kMacros;
    return { c.getX() + macro * w, c.getY(), w, c.getHeight() };
}

void MacroSection::layoutContent()
{
    for (int m = 0; m < kMacros; ++m)
    {
        const auto r = cell(m);
        knobs_[static_cast<size_t>(m)]->setBounds(r.getX() + 4, r.getY() + 1, kKnobW + 12, kKnobH);
    }
}

void MacroSection::paint(juce::Graphics& g)
{
    SectionBase::paint(g);
    const auto font = theme::ui(11.0f);
    g.setFont(font);
    for (int m = 0; m < kMacros; ++m)
    {
        const auto r = cell(m);
        const auto lines = summary(m);
        const bool assigned = lines[0] != "not assigned";

        if (m > 0) // hairline between macros
        {
            g.setColour(juce::Colours::white.withAlpha(0.05f));
            g.fillRect(juce::Rectangle<float>(static_cast<float>(r.getX()) - 4.0f, static_cast<float>(r.getY()) + 4.0f, 1.0f,
                                              static_cast<float>(r.getHeight()) - 8.0f));
        }

        const int maxLines = 3;
        const float lineH = 13.0f;
        // Centred on the knob body (the knob's label strip sits below it).
        const auto text = r.withTrimmedLeft(kKnobW + 24);
        const float bodyCentre = static_cast<float>(r.getY()) + 1.0f + (kKnobH - Knob::kLabelHeight) * 0.5f;
        auto y = bodyCentre - lineH * static_cast<float>(juce::jmin(maxLines, lines.size())) * 0.5f;
        for (int i = 0; i < juce::jmin(maxLines, lines.size()); ++i)
        {
            auto line = lines[i];
            if (i == maxLines - 1 && lines.size() > maxLines)
                line += "  (+" + juce::String(lines.size() - maxLines) + ")";
            g.setColour(assigned ? theme::textMain.withAlpha(0.85f) : theme::textDim.withAlpha(0.7f));
            g.drawText(line, juce::Rectangle<float>(static_cast<float>(text.getX()), y, static_cast<float>(text.getWidth()), lineH),
                       juce::Justification::centredLeft, true);
            y += lineH;
        }
    }
}

void MacroSection::mouseUp(const juce::MouseEvent& e)
{
    SectionBase::mouseUp(e); // title row -> onTitleClicked
    if (onSummaryClicked && !e.mods.isPopupMenu() && e.getMouseDownY() >= kTitleH && getLocalBounds().contains(e.getPosition()))
        onSummaryClicked();
}
} // namespace racso
