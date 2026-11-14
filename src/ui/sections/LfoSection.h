#pragma once

#include <array>

#include "ui/sections/SectionBase.h"

namespace racso
{
// LFO 1/2: one tab per LFO (wave, rate or tempo division, fade-in, to-pitch, sync / retrigger /
// poly). Both LFOs' controls exist and are registered; only the current tab is visible.
class LfoSection final : public SectionBase
{
public:
    explicit LfoSection(UiContext&);

private:
    struct Controls
    {
        Stepper* wave = nullptr;
        Knob* rate = nullptr;
        Stepper* div = nullptr;
        Knob *fade = nullptr, *pitch = nullptr;
        Switch *sync = nullptr, *retrig = nullptr, *poly = nullptr;
    };

    void layoutContent() override;
    std::array<Controls, 2> lfo_;
};
} // namespace racso
