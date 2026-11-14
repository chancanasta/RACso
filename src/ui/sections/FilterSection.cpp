#include "ui/sections/FilterSection.h"

#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
FilterSection::FilterSection(UiContext& ctx) : SectionBase("FILTER", theme::filter)
{
    mode_ = &addSwitch(ctx, pid::fltMode, "MODE");
    cutoff_ = &addKnob(ctx, pid::fltCutoff, "CUTOFF");
    res_ = &addKnob(ctx, pid::fltRes, "RES");
    sep_ = &addKnob(ctx, pid::fltSep, "SEP");
    drive_ = &addKnob(ctx, pid::fltDrive, "DRIVE");
    key_ = &addKnob(ctx, pid::fltKeytrack, "KEY");
    env_ = &addKnob(ctx, pid::fltEnvAmt, "ENV");
    lfo_ = &addKnob(ctx, pid::fltLfoAmt, "LFO");
    lfoSrc_ = &addSwitch(ctx, pid::fltLfoSrc, "SOURCE");
}

void FilterSection::layoutContent()
{
    const auto c = content();
    constexpr int modeW = 58;
    mode_->setBounds(c.getX(), c.getY() + 4, modeW, 15 + 5 * 15);

    const int x0 = c.getX() + modeW + 6;
    const int step = (c.getRight() - x0 - kKnobW) / 3;
    const int yA = c.getY() + 4, yB = yA + kKnobH + 18;
    int x = x0;
    for (auto* k : { cutoff_, res_, sep_, drive_ })
    {
        k->setBounds(x, yA, kKnobW, kKnobH);
        x += step;
    }
    x = x0;
    for (auto* k : { key_, env_, lfo_ })
    {
        k->setBounds(x, yB, kKnobW, kKnobH);
        x += step;
    }
    lfoSrc_->setBounds(x - 2, yB + 4, c.getRight() - x + 2, 45);
}
} // namespace racso
