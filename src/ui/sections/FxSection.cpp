#include "ui/sections/FxSection.h"

#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
namespace
{
constexpr int kCols[] = { 2, 3, 2 }; // knob columns per effect
constexpr int kSepW = 12;            // gap with a hairline between effects
} // namespace

FxSection::FxSection(UiContext& ctx) : SectionBase("FX", theme::fx)
{
    chorusOn_ = &addSwitch(ctx, pid::chorusOn, "CHORUS");
    chorusRate_ = &addKnob(ctx, pid::chorusRate, "RATE");
    chorusDepth_ = &addKnob(ctx, pid::chorusDepth, "DEPTH");
    chorusMix_ = &addKnob(ctx, pid::chorusMix, "MIX");
    chorusMode_ = &addSwitch(ctx, pid::chorusMode, "MODE");

    delayOn_ = &addSwitch(ctx, pid::delayOn, "DELAY");
    timeL_ = &addKnob(ctx, pid::delayTimeL, "TIME L");
    timeR_ = &addKnob(ctx, pid::delayTimeR, "TIME R");
    divL_ = &addStepper(ctx, pid::delayDivL, "TIME L");
    divR_ = &addStepper(ctx, pid::delayDivR, "TIME R");
    feedback_ = &addKnob(ctx, pid::delayFeedback, "FDBK");
    lowpass_ = &addKnob(ctx, pid::delayLowpass, "LP");
    highpass_ = &addKnob(ctx, pid::delayHighpass, "HP");
    duck_ = &addKnob(ctx, pid::delayDuck, "DUCK");
    delayMix_ = &addKnob(ctx, pid::delayMix, "MIX");
    delaySync_ = &addSwitch(ctx, pid::delaySync, "SYNC");
    delayPing_ = &addSwitch(ctx, pid::delayPingpong, "PING");
    followBool(ctx, pid::delaySync, [this](bool sync)
               {
                   timeL_->setVisible(!sync);
                   timeR_->setVisible(!sync);
                   divL_->setVisible(sync);
                   divR_->setVisible(sync);
               });

    reverbOn_ = &addSwitch(ctx, pid::reverbOn, "REVERB");
    size_ = &addKnob(ctx, pid::reverbSize, "SIZE");
    decay_ = &addKnob(ctx, pid::reverbDecay, "DECAY");
    predelay_ = &addKnob(ctx, pid::reverbPredelay, "PRE");
    damping_ = &addKnob(ctx, pid::reverbDamping, "DAMP");
    mod_ = &addKnob(ctx, pid::reverbMod, "MOD");
    reverbMix_ = &addKnob(ctx, pid::reverbMix, "MIX");
}

juce::Rectangle<int> FxSection::column(int index) const
{
    const auto c = content();
    const int totalCols = kCols[0] + kCols[1] + kCols[2];
    const int colW = (c.getWidth() - 2 * kSepW) / totalCols;
    int x = c.getX();
    for (int i = 0; i < index; ++i)
        x += kCols[i] * colW + kSepW;
    return { x, c.getY(), kCols[index] * colW, c.getHeight() };
}

void FxSection::layoutContent()
{
    const auto c = content();
    const int yA = c.getY() + 2, yB = yA + kKnobH, yC = yB + kKnobH;
    const auto cell = [&](int effect, int col, int y, int w = kKnobW)
    {
        const auto r = column(effect);
        const int colW = r.getWidth() / kCols[effect];
        return juce::Rectangle<int>(r.getX() + col * colW + (colW - w) / 2, y, w, kKnobH);
    };

    // On/off switches sit in the title row, one over each column (left of the column).
    const int onY = 5;
    for (auto [sw, effect] : { std::pair { chorusOn_, 0 }, std::pair { delayOn_, 1 }, std::pair { reverbOn_, 2 } })
    {
        const auto r = column(effect);
        const int x = effect == 0 ? r.getX() + 26 : r.getX();
        sw->setBounds(x, onY, r.getRight() - x, kToggleH);
    }

    chorusRate_->setBounds(cell(0, 0, yA));
    chorusDepth_->setBounds(cell(0, 1, yA));
    chorusMix_->setBounds(cell(0, 0, yB));
    chorusMode_->setBounds(cell(0, 1, yB + 4).withHeight(45));

    timeL_->setBounds(cell(1, 0, yA));
    timeR_->setBounds(cell(1, 1, yA));
    divL_->setBounds(cell(1, 0, yA, kKnobW + 4));
    divR_->setBounds(cell(1, 1, yA, kKnobW + 4));
    feedback_->setBounds(cell(1, 2, yA));
    lowpass_->setBounds(cell(1, 0, yB));
    highpass_->setBounds(cell(1, 1, yB));
    duck_->setBounds(cell(1, 2, yB));
    delayMix_->setBounds(cell(1, 0, yC));
    const auto delayCol = column(1);
    const int togglesX = delayCol.getX() + delayCol.getWidth() / 3 + 8;
    delaySync_->setBounds(togglesX, yC + 8, delayCol.getRight() - togglesX, kToggleH);
    delayPing_->setBounds(togglesX, yC + 28, delayCol.getRight() - togglesX, kToggleH);

    size_->setBounds(cell(2, 0, yA));
    decay_->setBounds(cell(2, 1, yA));
    predelay_->setBounds(cell(2, 0, yB));
    damping_->setBounds(cell(2, 1, yB));
    mod_->setBounds(cell(2, 0, yC));
    reverbMix_->setBounds(cell(2, 1, yC));
}

void FxSection::paint(juce::Graphics& g)
{
    SectionBase::paint(g);
    g.setColour(accent().withAlpha(0.18f));
    for (int i = 1; i < 3; ++i)
    {
        const auto r = column(i);
        g.fillRect(juce::Rectangle<float>(static_cast<float>(r.getX() - kSepW / 2), static_cast<float>(r.getY() + 4), 1.0f,
                                          static_cast<float>(r.getHeight() - 8)));
    }
}
} // namespace racso
