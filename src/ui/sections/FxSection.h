#pragma once

#include "ui/sections/SectionBase.h"

namespace racso
{
// FX: three mini-columns, CHORUS | DELAY | REVERB, each headed by its on/off switch in the title
// row. Delay times swap for tempo divisions while the delay is synced.
class FxSection final : public SectionBase
{
public:
    explicit FxSection(UiContext&);

    void paint(juce::Graphics&) override;

private:
    void layoutContent() override;
    float titleRuleRight() const override { return 0.0f; } // the effect switches use the title row
    juce::Rectangle<int> column(int index) const; // 0 chorus, 1 delay, 2 reverb (content area)

    Switch *chorusOn_ = nullptr, *chorusMode_ = nullptr;
    Knob *chorusRate_ = nullptr, *chorusDepth_ = nullptr, *chorusMix_ = nullptr;

    Switch *delayOn_ = nullptr, *delaySync_ = nullptr, *delayPing_ = nullptr;
    Knob *timeL_ = nullptr, *timeR_ = nullptr, *feedback_ = nullptr, *lowpass_ = nullptr, *highpass_ = nullptr;
    Knob *duck_ = nullptr, *delayMix_ = nullptr;
    Stepper *divL_ = nullptr, *divR_ = nullptr;

    Switch* reverbOn_ = nullptr;
    Knob *size_ = nullptr, *decay_ = nullptr, *predelay_ = nullptr, *damping_ = nullptr, *mod_ = nullptr, *reverbMix_ = nullptr;
};
} // namespace racso
