#include "ui/sections/ModSection.h"

#include "dsp/Choices.h"
#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
juce::String shortModSourceName(int src)
{
    static const char* const names[] = { "-",    "LFO1", "LFO2", "F.ENV", "A.ENV", "M.ENV", "VEL",  "KEY",  "WHEEL",
                                         "AFT",  "EXPR", "BEND", "MAC1",  "MAC2",  "MAC3",  "MAC4", "RAND" };
    static_assert(std::size(names) == static_cast<size_t>(ModSrc::Count));
    return src >= 0 && src < static_cast<int>(std::size(names)) ? names[src] : "?";
}

juce::String shortModDestName(int dst)
{
    static const char* const names[] = { "-",      "PITCH1", "PITCH2", "SHAPE1", "SHAPE2", "PW1",    "PW2",    "MIX",
                                         "RING",   "NOISE",  "CUTOFF", "RES",    "SEP",    "DRIVE",  "AMP",    "PAN",
                                         "LFO1 R", "LFO2 R", "REPEAT", "CHORUS", "DELAY",  "REVERB" };
    static_assert(std::size(names) == static_cast<size_t>(ModDst::Count));
    return dst >= 0 && dst < static_cast<int>(std::size(names)) ? names[dst] : "?";
}

ModSection::ModSection(UiContext& ctx) : SectionBase("MOD MATRIX", theme::neutral)
{
    for (int s = 0; s < kSlots; ++s)
    {
        auto& slot = slots_[static_cast<size_t>(s)];
        slot.src = ctx.apvts.getRawParameterValue(pid::mod(s + 1, "src"));
        slot.dst = ctx.apvts.getRawParameterValue(pid::mod(s + 1, "dst"));
        slot.amt = ctx.apvts.getRawParameterValue(pid::mod(s + 1, "amt"));
        jassert(slot.src != nullptr && slot.dst != nullptr && slot.amt != nullptr);
    }
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    poll();
    startTimerHz(10);
}

ModSection::~ModSection() { stopTimer(); }

bool ModSection::poll()
{
    bool changed = false;
    for (auto& s : slots_)
    {
        if (s.src == nullptr || s.dst == nullptr || s.amt == nullptr)
            continue;
        const int src = juce::roundToInt(s.src->load());
        const int dst = juce::roundToInt(s.dst->load());
        const float amt = s.amt->load();
        if (src != s.lastSrc || dst != s.lastDst || !juce::approximatelyEqual(amt, s.lastAmt))
        {
            s.lastSrc = src;
            s.lastDst = dst;
            s.lastAmt = amt;
            changed = true;
        }
    }
    if (changed)
        repaint();
    return changed;
}

juce::String ModSection::rowText(int slot) const
{
    const auto& s = slots_[static_cast<size_t>(slot)];
    if (s.lastSrc <= 0 || s.lastDst <= 0)
        return juce::String::fromUTF8("\xe2\x80\x94"); // em dash: unused slot
    const int pct = juce::roundToInt(s.lastAmt * 100.0f);
    return shortModSourceName(s.lastSrc) + juce::String::fromUTF8(" \xe2\x86\x92 ") + shortModDestName(s.lastDst) + "  "
           + (pct > 0 ? "+" : "") + juce::String(pct);
}

void ModSection::paint(juce::Graphics& g)
{
    SectionBase::paint(g);

    const auto c = content();
    const float rowH = static_cast<float>(c.getHeight()) / kSlots;
    const auto font = theme::ui(11.0f);
    for (int i = 0; i < kSlots; ++i)
    {
        const auto row = juce::Rectangle<float>(static_cast<float>(c.getX()), static_cast<float>(c.getY()) + rowH * static_cast<float>(i),
                                                static_cast<float>(c.getWidth()), rowH);
        if (i % 2 == 0)
        {
            g.setColour(juce::Colours::white.withAlpha(0.025f));
            g.fillRoundedRectangle(row, 2.0f);
        }
        const auto& s = slots_[static_cast<size_t>(i)];
        const bool used = s.lastSrc > 0 && s.lastDst > 0;

        g.setFont(font);
        g.setColour(theme::textDim);
        g.drawText(juce::String(i + 1), row.withWidth(14.0f).withX(row.getX() + 2.0f), juce::Justification::centredLeft, false);

        const auto text = row.withTrimmedLeft(18.0f).withTrimmedRight(2.0f);
        if (!used)
        {
            g.setColour(theme::textDim.withAlpha(0.6f));
            g.drawText(rowText(i), text, juce::Justification::centredLeft, false);
            continue;
        }
        const int pct = juce::roundToInt(s.lastAmt * 100.0f);
        g.setColour(theme::textMain);
        g.drawText(shortModSourceName(s.lastSrc) + juce::String::fromUTF8(" \xe2\x86\x92 ") + shortModDestName(s.lastDst), text,
                   juce::Justification::centredLeft, true);
        g.setColour(pct >= 0 ? theme::lfo : theme::env);
        g.drawText((pct > 0 ? "+" : "") + juce::String(pct), text, juce::Justification::centredRight, false);
    }
}

void ModSection::mouseUp(const juce::MouseEvent& e)
{
    SectionBase::mouseUp(e); // title row -> onTitleClicked
    if (onClicked && !e.mods.isPopupMenu() && getLocalBounds().contains(e.getPosition()) && e.getMouseDownY() >= kTitleH)
        onClicked();
}
} // namespace racso
