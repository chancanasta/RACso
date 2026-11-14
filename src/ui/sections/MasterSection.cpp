#include "ui/sections/MasterSection.h"

#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
MasterSection::MasterSection(UiContext& ctx) : SectionBase("MASTER", theme::neutral)
{
    volume_ = &addKnob(ctx, pid::outVolume, "VOLUME");
    octave_ = &addStepper(ctx, pid::masterOctave, "OCTAVE");
    bendUp_ = &addStepper(ctx, pid::voiceBendUp, "BEND UP");
    bendDown_ = &addStepper(ctx, pid::voiceBendDown, "BEND DN");
    pan_ = &addSwitch(ctx, pid::outPanMode, "PAN");
}

void MasterSection::layoutContent()
{
    const auto c = content();
    const int y = c.getY() + 1;
    constexpr int stW = 52, panW = 68;
    const int gap = (c.getWidth() - kKnobW - 3 * stW - panW) / 4;
    int x = c.getX();
    volume_->setBounds(x, y, kKnobW, kKnobH);
    x += kKnobW + gap;
    for (auto* s : { octave_, bendUp_, bendDown_ })
    {
        s->setBounds(x, y, stW, kKnobH);
        x += stW + gap;
    }
    pan_->setBounds(x + 4, y - 2, c.getRight() - x - 4, kKnobH + 2);
}
} // namespace racso
