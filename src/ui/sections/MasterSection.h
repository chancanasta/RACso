#pragma once

#include "ui/sections/SectionBase.h"

namespace racso
{
// MASTER: output volume, master octave, pitch-bend ranges and voice pan mode.
class MasterSection final : public SectionBase
{
public:
    explicit MasterSection(UiContext&);

private:
    void layoutContent() override;
    Knob* volume_ = nullptr;
    Stepper *octave_ = nullptr, *bendUp_ = nullptr, *bendDown_ = nullptr;
    Switch* pan_ = nullptr;
};
} // namespace racso
