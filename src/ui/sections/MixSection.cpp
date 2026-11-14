#include "ui/sections/MixSection.h"

#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
MixSection::MixSection(UiContext& ctx) : SectionBase("MIX", theme::neutral)
{
    balance_ = &addKnob(ctx, pid::mixBalance, "BALANCE");
    ring_ = &addKnob(ctx, pid::mixRing, "RING");
    noise_ = &addKnob(ctx, pid::mixNoise, "NOISE");
    noiseType_ = &addSwitch(ctx, pid::mixNoiseType, "TYPE");
}

void MixSection::layoutContent()
{
    const auto c = content();
    const int gap = c.getWidth() - 2 * kKnobW;
    balance_->setBounds(c.getX() - 4, c.getY() + 4, kKnobW + 10, kKnobH);
    ring_->setBounds(c.getX() + kKnobW + gap, c.getY() + 4, kKnobW, kKnobH);
    const int y = c.getY() + 4 + kKnobH + 18;
    noise_->setBounds(c.getX(), y, kKnobW, kKnobH);
    noiseType_->setBounds(c.getX() + kKnobW + gap - 4, y + 4, c.getRight() - (c.getX() + kKnobW + gap - 4), 45);
}
} // namespace racso
