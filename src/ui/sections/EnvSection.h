#pragma once

#include "ui/sections/SectionBase.h"

namespace racso
{
// ENVELOPES, two tabs:
//   FILTER    - filter envelope DADSR, repeat (free rate or tempo division), to-pitch, velocity amount
//   AMP · MOD - amp envelope ADSR, velocity to amp, mod envelope A / D / mode, velocity to attack / release
class EnvSection final : public SectionBase
{
public:
    explicit EnvSection(UiContext&);

private:
    void layoutContent() override;

    // Filter tab
    Knob *fDelay_ = nullptr, *fAttack_ = nullptr, *fDecay_ = nullptr, *fSustain_ = nullptr, *fRelease_ = nullptr;
    Switch *repeat_ = nullptr, *repeatSync_ = nullptr;
    Knob* repeatRate_ = nullptr;
    Stepper* repeatDiv_ = nullptr;
    Knob *toPitch_ = nullptr, *velEnv_ = nullptr;
    // Amp / mod tab
    Knob *aAttack_ = nullptr, *aDecay_ = nullptr, *aSustain_ = nullptr, *aRelease_ = nullptr, *velAmp_ = nullptr;
    Knob *mAttack_ = nullptr, *mDecay_ = nullptr, *velAttack_ = nullptr, *velRelease_ = nullptr;
    Switch* mMode_ = nullptr;
};
} // namespace racso
