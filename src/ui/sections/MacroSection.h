#pragma once

#include <array>
#include <atomic>

#include "ui/sections/SectionBase.h"

namespace racso
{
// MACROS: the four macro knobs, each with a read-only summary of its assignments
// ("CUTOFF +40", ...). The assignments themselves (macroM.dstK / amtK) are edited in Task 16's macro
// panel, opened by a click on the title (onTitleClicked) or on a summary (onSummaryClicked).
class MacroSection final : public SectionBase, private juce::Timer
{
public:
    static constexpr int kMacros = 4, kAssignments = 4;

    explicit MacroSection(UiContext&);
    ~MacroSection() override;

    std::function<void()> onSummaryClicked;

    juce::StringArray summary(int macro) const; // lines shown next to macro `macro` (0-based)
    bool poll();                                // true if any assignment changed

    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    struct Assignment
    {
        std::atomic<float>* dst = nullptr;
        std::atomic<float>* amt = nullptr;
        int lastDst = -1;
        float lastAmt = 0.0f;
    };

    void timerCallback() override { poll(); }
    void layoutContent() override;
    juce::Rectangle<int> cell(int macro) const;

    std::array<Knob*, kMacros> knobs_ {};
    std::array<std::array<Assignment, kAssignments>, kMacros> assign_ {};
};
} // namespace racso
