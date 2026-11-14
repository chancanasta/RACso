#include "ui/sections/EnvSection.h"

#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
EnvSection::EnvSection(UiContext& ctx) : SectionBase("ENVELOPES", theme::env)
{
    setTabs({ "FILTER", "AMP / MOD" });

    setTarget(&page(0));
    fDelay_ = &addKnob(ctx, pid::fenvDelay, "DELAY");
    fAttack_ = &addKnob(ctx, pid::fenvAttack, "ATTACK");
    fDecay_ = &addKnob(ctx, pid::fenvDecay, "DECAY");
    fSustain_ = &addKnob(ctx, pid::fenvSustain, "SUSTAIN");
    fRelease_ = &addKnob(ctx, pid::fenvRelease, "RELEASE");
    repeat_ = &addSwitch(ctx, pid::fenvRepeat, "REPEAT");
    repeatSync_ = &addSwitch(ctx, pid::fenvRepeatSync, "SYNC");
    repeatRate_ = &addKnob(ctx, pid::fenvRepeatRate, "RATE");
    repeatDiv_ = &addStepper(ctx, pid::fenvRepeatDiv, "RATE");
    toPitch_ = &addKnob(ctx, pid::fenvToPitch, "PITCH");
    velEnv_ = &addKnob(ctx, pid::velEnvAmt, "VELO");
    followBool(ctx, pid::fenvRepeatSync, [this](bool sync)
               {
                   repeatRate_->setVisible(!sync);
                   repeatDiv_->setVisible(sync);
               });

    setTarget(&page(1));
    aAttack_ = &addKnob(ctx, pid::aenvAttack, "ATTACK");
    aDecay_ = &addKnob(ctx, pid::aenvDecay, "DECAY");
    aSustain_ = &addKnob(ctx, pid::aenvSustain, "SUSTAIN");
    aRelease_ = &addKnob(ctx, pid::aenvRelease, "RELEASE");
    velAmp_ = &addKnob(ctx, pid::velAmp, "VELO");
    mAttack_ = &addKnob(ctx, pid::menvAttack, "MOD A");
    mDecay_ = &addKnob(ctx, pid::menvDecay, "MOD D");
    mMode_ = &addSwitch(ctx, pid::menvMode, "MOD");
    velAttack_ = &addKnob(ctx, pid::velAttack, "VEL A");
    velRelease_ = &addKnob(ctx, pid::velRelease, "VEL R");
    setTarget(nullptr);
}

void EnvSection::layoutContent()
{
    const auto c = content();
    const int yA = c.getY() + 4, yB = yA + kKnobH + 18;
    const int step = (c.getWidth() - kKnobW) / 4; // five columns across the section
    const auto col = [&](int i) { return c.getX() + i * step; };

    int i = 0;
    for (auto* k : { fDelay_, fAttack_, fDecay_, fSustain_, fRelease_ })
        k->setBounds(col(i++), yA, kKnobW, kKnobH);
    repeat_->setBounds(col(0) + 4, yB + 9, 2 * step - 8, kToggleH);
    repeatSync_->setBounds(col(0) + 4, yB + 29, 2 * step - 8, kToggleH);
    repeatRate_->setBounds(col(2), yB, kKnobW, kKnobH);
    repeatDiv_->setBounds(col(2) - 6, yB, kKnobW + 12, kKnobH);
    toPitch_->setBounds(col(3), yB, kKnobW, kKnobH);
    velEnv_->setBounds(col(4), yB, kKnobW, kKnobH);

    i = 0;
    for (auto* k : { aAttack_, aDecay_, aSustain_, aRelease_, velAmp_ })
        k->setBounds(col(i++), yA, kKnobW, kKnobH);
    mAttack_->setBounds(col(0), yB, kKnobW, kKnobH);
    mDecay_->setBounds(col(1), yB, kKnobW, kKnobH);
    mMode_->setBounds(col(2) + 4, yB + 4, step, 45);
    velAttack_->setBounds(col(3), yB, kKnobW, kKnobH);
    velRelease_->setBounds(col(4), yB, kKnobW, kKnobH);
}
} // namespace racso
