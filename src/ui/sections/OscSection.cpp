#include "ui/sections/OscSection.h"

#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
OscSection::OscSection(UiContext& ctx, WaveBank& bank, int oscIndex)
    : SectionBase("OSC " + juce::String(oscIndex), theme::osc), osc_(oscIndex)
{
    const bool two = oscIndex == 2;
    const juce::String waveId = two ? pid::osc2Wave : pid::osc1Wave;
    const juce::String shapeId = two ? pid::osc2Shape : pid::osc1Shape;
    const juce::String pwId = two ? pid::osc2Pw : pid::osc1Pw;

    display_ = &own(std::make_unique<WaveDisplay>(bank, ctx.apvts, waveId, shapeId, pwId, accent()));
    display_->onClick = [this]
    {
        if (onWaveDisplayClicked)
            onWaveDisplayClicked();
    };

    wave_ = &addStepper(ctx, waveId, "WAVE");
    shape_ = &addKnob(ctx, shapeId, "SHAPE");
    pw_ = &addKnob(ctx, pwId, "PW");
    if (two)
    {
        octave_ = &addStepper(ctx, pid::osc2Octave, "OCT");
        semi_ = &addStepper(ctx, pid::osc2Semi, "SEMI");
        sync_ = &addSwitch(ctx, pid::osc2Sync, "SYNC");
        fine_ = &addKnob(ctx, pid::osc2Fine, "FINE");
    }
}

void OscSection::layoutContent()
{
    const auto c = content();
    const int scopeW = osc_ == 2 ? 150 : c.getWidth();
    display_->setBounds(c.getX(), c.getY() + 2, scopeW, 44);
    wave_->setBounds(c.getX(), display_->getBottom() + 5, scopeW, 20);

    if (osc_ == 2)
    {
        const int x = c.getX() + scopeW + 8;
        const int w = c.getRight() - x;
        octave_->setBounds(x, c.getY() + 2, w, 20);
        semi_->setBounds(x, octave_->getBottom() + 4, w, 20);
        sync_->setBounds(x + 2, semi_->getBottom() + 6, w - 2, kToggleH);
    }

    // Knob row, left-aligned with the scope.
    const int y = c.getY() + 4 + kKnobH + 18; // the second knob row of every row-1 section
    const int step = kKnobW + 10;
    int x = c.getX() + (osc_ == 2 ? 0 : (c.getWidth() - (2 * kKnobW + 10)) / 2);
    for (auto* k : { shape_, pw_, fine_ })
    {
        if (k == nullptr)
            continue;
        k->setBounds(x, y, kKnobW, kKnobH);
        x += step;
    }
}
} // namespace racso
