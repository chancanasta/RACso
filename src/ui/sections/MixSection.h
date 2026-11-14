#pragma once

#include "ui/sections/SectionBase.h"

namespace racso
{
// MIX: oscillator balance, ring modulator level, noise level and colour.
class MixSection final : public SectionBase
{
public:
    explicit MixSection(UiContext&);

private:
    void layoutContent() override;
    Knob *balance_ = nullptr, *ring_ = nullptr, *noise_ = nullptr;
    Switch* noiseType_ = nullptr;
};
} // namespace racso
