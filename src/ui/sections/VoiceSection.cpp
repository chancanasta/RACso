#include "ui/sections/VoiceSection.h"

#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
VoiceSection::VoiceSection(UiContext& ctx) : SectionBase("VOICE / GLIDE", theme::neutral)
{
    mode_ = &addSwitch(ctx, pid::voiceMode, "MODE");
    poly_ = &addStepper(ctx, pid::voicePoly, "VOICES");
    detune_ = &addKnob(ctx, pid::voiceUniDetune, "DETUNE");
    width_ = &addKnob(ctx, pid::voiceUniSpread, "WIDTH");
    glideMode_ = &addSwitch(ctx, pid::glideMode, "GLIDE");
    glideTime_ = &addKnob(ctx, pid::glideTime, "TIME");
    glideSpread_ = &addKnob(ctx, pid::glideSpread, "SPREAD");
    glideType_ = &addSwitch(ctx, pid::glideType, "TYPE");
    legato_ = &addSwitch(ctx, pid::voiceLegato, "LEGATO");
    unison_ = &addStepper(ctx, pid::voiceUnison, "UNISON");
}

void VoiceSection::layoutContent()
{
    const auto c = content();
    constexpr int swW = 60;
    const int x1 = c.getX() + swW + 2;
    const int step = (c.getRight() - x1 - kKnobW) / 2;
    const int yA = c.getY() + 2, yB = yA + kKnobH, yC = yB + kKnobH + 22;

    mode_->setBounds(c.getX(), yA + 2, swW, kKnobH - 4);
    poly_->setBounds(x1, yA, kKnobW, kKnobH);
    detune_->setBounds(x1 + step, yA, kKnobW, kKnobH);
    width_->setBounds(x1 + 2 * step, yA, kKnobW, kKnobH);

    glideMode_->setBounds(c.getX(), yB + 2, swW, kKnobH - 4);
    glideTime_->setBounds(x1, yB, kKnobW, kKnobH);
    glideSpread_->setBounds(x1 + step, yB, kKnobW, kKnobH);
    glideType_->setBounds(x1 + 2 * step + 4, yB + 2, c.getRight() - (x1 + 2 * step + 4), 45);

    legato_->setBounds(c.getX(), yC, swW + 10, kToggleH);
    unison_->setBounds(x1 + step - 8, yC - 2, c.getRight() - (x1 + step - 8), 20);
}
} // namespace racso
