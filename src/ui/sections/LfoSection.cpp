#include "ui/sections/LfoSection.h"

#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
LfoSection::LfoSection(UiContext& ctx) : SectionBase("LFO", theme::lfo)
{
    setTabs({ "1", "2" });
    for (int n = 1; n <= 2; ++n)
    {
        setTarget(&page(n - 1));
        auto& l = lfo_[static_cast<size_t>(n - 1)];
        const auto id = [n](const char* field) { return juce::String(pid::lfo(n, field)); };
        l.wave = &addStepper(ctx, id("wave"), "WAVE");
        l.rate = &addKnob(ctx, id("rate"), "RATE");
        l.div = &addStepper(ctx, id("div"), "RATE");
        l.fade = &addKnob(ctx, id("fade"), "FADE");
        l.pitch = &addKnob(ctx, id("toPitch"), "PITCH");
        l.sync = &addSwitch(ctx, id("sync"), "SYNC");
        l.retrig = &addSwitch(ctx, id("retrig"), "RETRIG");
        l.poly = &addSwitch(ctx, id("poly"), "POLY");
        followBool(ctx, id("sync"), [&l](bool sync)
                   {
                       l.rate->setVisible(!sync);
                       l.div->setVisible(sync);
                   });
    }
    setTarget(nullptr);
}

void LfoSection::layoutContent()
{
    const auto c = content();
    const int yA = c.getY() + 2, yB = yA + kKnobH, yC = yB + kKnobH + 22;
    const int step = (c.getWidth() - kKnobW) / 2;
    const int w = c.getWidth() / 3;
    for (auto& l : lfo_)
    {
        l.wave->setBounds(c.getX(), yA, c.getWidth(), kKnobH);
        l.rate->setBounds(c.getX(), yB, kKnobW, kKnobH);
        l.div->setBounds(c.getX() - 4, yB, kKnobW + 8, kKnobH);
        l.fade->setBounds(c.getX() + step, yB, kKnobW, kKnobH);
        l.pitch->setBounds(c.getX() + 2 * step, yB, kKnobW, kKnobH);
        l.sync->setBounds(c.getX(), yC, w, kToggleH);
        l.retrig->setBounds(c.getX() + w - 4, yC, w + 8, kToggleH);
        l.poly->setBounds(c.getX() + 2 * w + 8, yC, c.getRight() - (c.getX() + 2 * w + 8), kToggleH);
    }
}
} // namespace racso
