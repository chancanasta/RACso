#pragma once

#include <array>
#include <atomic>

#include "ui/sections/SectionBase.h"

namespace racso
{
// Short names for the modulation source / destination choices (summary rows, macro section).
juce::String shortModSourceName(int src);
juce::String shortModDestName(int dst);

// MOD MATRIX summary: one read-only row per slot, "SRC > DST  amt" ("—" for an unused slot).
// A click anywhere calls onClicked (Task 16 opens the matrix editor there). The slot parameters are
// polled at 10 Hz and the section repaints only when one changed.
class ModSection final : public SectionBase, private juce::Timer
{
public:
    static constexpr int kSlots = 8;

    explicit ModSection(UiContext&);
    ~ModSection() override;

    std::function<void()> onClicked;

    juce::String rowText(int slot) const; // what row `slot` (0-based) shows
    bool poll();                          // re-reads the slots now; true if anything changed

    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    struct Slot
    {
        std::atomic<float>* src = nullptr;
        std::atomic<float>* dst = nullptr;
        std::atomic<float>* amt = nullptr;
        int lastSrc = -1, lastDst = -1;
        float lastAmt = 0.0f;
    };

    void timerCallback() override { poll(); }

    std::array<Slot, kSlots> slots_;
};
} // namespace racso
