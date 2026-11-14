#pragma once

#include "ui/sections/SectionBase.h"

namespace racso
{
// FILTER: mode, cutoff, resonance, separation, drive, key tracking, envelope and LFO amounts.
class FilterSection final : public SectionBase
{
public:
    explicit FilterSection(UiContext&);

private:
    void layoutContent() override;
    Switch *mode_ = nullptr, *lfoSrc_ = nullptr;
    Knob *cutoff_ = nullptr, *res_ = nullptr, *sep_ = nullptr, *drive_ = nullptr;
    Knob *key_ = nullptr, *env_ = nullptr, *lfo_ = nullptr;
};
} // namespace racso
