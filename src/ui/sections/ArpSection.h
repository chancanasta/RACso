#pragma once

#include "dsp/ChordMemory.h"
#include "ui/sections/SectionBase.h"

namespace racso
{
// ARP / CHORD: arpeggiator (on, latch, rate or tempo division, gate, swing, mode, octaves, sync,
// internal tempo) and chord memory (on, LEARN). LEARN is a toggle: lit while the chord memory is
// learning (pressed -> ChordMemory::beginLearn(), pressed again -> endLearn()); a timer keeps it in
// step with the chord memory (e.g. after a patch load); ending a learn calls onLearnEnded.
class ArpSection final : public SectionBase, private juce::Timer
{
public:
    ArpSection(UiContext&, ChordMemory&);
    ~ArpSection() override;

    juce::Button& learnButton() noexcept;

    // Called (message thread) after the LEARN button ended a learn: the chord memory may have
    // changed, which is saved state but not a parameter (the editor tells the host).
    std::function<void()> onLearnEnded;

private:
    class LearnButton;

    void layoutContent() override;
    void timerCallback() override;

    ChordMemory& chord_;
    Switch *on_ = nullptr, *latch_ = nullptr, *sync_ = nullptr, *chordOn_ = nullptr;
    Knob *rate_ = nullptr, *gate_ = nullptr, *swing_ = nullptr, *tempo_ = nullptr;
    Stepper *div_ = nullptr, *mode_ = nullptr, *octaves_ = nullptr;
    std::unique_ptr<LearnButton> learn_;
    std::function<void(const juce::String&, const juce::String&)> touch_;
};
} // namespace racso
