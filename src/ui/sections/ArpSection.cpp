#include "ui/sections/ArpSection.h"

#include "dsp/Params.h"
#include "ui/Theme.h"

namespace racso
{
// Rounded key with a caption; filled with the accent colour while on.
class ArpSection::LearnButton final : public juce::Button
{
public:
    explicit LearnButton(juce::Colour accent) : juce::Button("LEARN"), accent_(accent)
    {
        setButtonText("LEARN");
        setTitle("Chord Learn");
        setClickingTogglesState(true);
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto b = getLocalBounds().toFloat().reduced(0.5f);
        const bool on = getToggleState();
        auto base = on ? accent_.withMultipliedBrightness(0.85f) : theme::buttonBg;
        if (down)
            base = base.darker(0.25f);
        else if (highlighted)
            base = base.brighter(0.15f);
        if (on)
        {
            g.setColour(accent_.withAlpha(0.25f));
            g.fillRoundedRectangle(b.expanded(1.5f), 5.0f);
        }
        juce::ColourGradient fill(base.brighter(0.12f), 0.0f, b.getY(), base.darker(0.2f), 0.0f, b.getBottom(), false);
        g.setGradientFill(fill);
        g.fillRoundedRectangle(b, 4.0f);
        g.setColour(on ? accent_.brighter(0.3f) : theme::buttonEdge);
        g.drawRoundedRectangle(b, 4.0f, 1.0f);
        g.setFont(theme::ui(11.0f).withExtraKerningFactor(0.12f));
        g.setColour(on ? juce::Colour(0xff10140e) : theme::textMain);
        g.drawText(getButtonText(), b, juce::Justification::centred, false);
    }

private:
    juce::Colour accent_;
};

ArpSection::ArpSection(UiContext& ctx, ChordMemory& chord) : SectionBase("ARP / CHORD", theme::lfo), chord_(chord)
{
    on_ = &addSwitch(ctx, pid::arpOn, "ARP");
    latch_ = &addSwitch(ctx, pid::arpLatch, "LATCH");
    rate_ = &addKnob(ctx, pid::arpRate, "RATE");
    div_ = &addStepper(ctx, pid::arpDiv, "RATE");
    gate_ = &addKnob(ctx, pid::arpGate, "GATE");
    swing_ = &addKnob(ctx, pid::arpSwing, "SWING");
    mode_ = &addStepper(ctx, pid::arpMode, "MODE");
    octaves_ = &addStepper(ctx, pid::arpOctaves, "OCT");
    tempo_ = &addKnob(ctx, pid::tempoInternal, "TEMPO");
    sync_ = &addSwitch(ctx, pid::arpSync, "SYNC");
    chordOn_ = &addSwitch(ctx, pid::chordOn, "CHORD");
    followBool(ctx, pid::arpSync, [this](bool sync)
               {
                   rate_->setVisible(!sync);
                   div_->setVisible(sync);
               });

    learn_ = std::make_unique<LearnButton>(accent());
    learn_->setToggleState(chord_.isLearning(), juce::dontSendNotification);
    learn_->onClick = [this]
    {
        if (learn_->getToggleState())
            chord_.beginLearn();
        else
        {
            chord_.endLearn();
            if (onLearnEnded)
                onLearnEnded();
        }
        if (touch_)
            touch_("Chord Learn", learn_->getToggleState() ? "Play a chord" : "Off");
    };
    addAndMakeVisible(*learn_);
    touch_ = ctx.touch;
    startTimerHz(10);
}

ArpSection::~ArpSection() { stopTimer(); }

juce::Button& ArpSection::learnButton() noexcept { return *learn_; }

void ArpSection::timerCallback()
{
    const bool learning = chord_.isLearning();
    if (learn_->getToggleState() != learning)
        learn_->setToggleState(learning, juce::dontSendNotification);
}

void ArpSection::layoutContent()
{
    const auto c = content();
    const int step = (c.getWidth() - kKnobW) / 3;
    const auto col = [&](int i) { return c.getX() + i * step; };
    const int yA = c.getY() + 2, yB = yA + kKnobH, yC = yB + kKnobH + 22;

    on_->setBounds(col(0), yA + 10, step + 2, kToggleH);
    latch_->setBounds(col(0), yA + 30, step + 2, kToggleH);
    rate_->setBounds(col(1), yA, kKnobW, kKnobH);
    div_->setBounds(col(1) - 4, yA, kKnobW + 8, kKnobH);
    gate_->setBounds(col(2), yA, kKnobW, kKnobH);
    swing_->setBounds(col(3), yA, kKnobW, kKnobH);

    mode_->setBounds(col(0), yB, step + kKnobW - 4, kKnobH);
    octaves_->setBounds(col(2) - 2, yB, kKnobW + 4, kKnobH);
    tempo_->setBounds(col(3), yB, kKnobW, kKnobH);

    sync_->setBounds(col(0), yC, step, kToggleH);
    chordOn_->setBounds(col(1), yC, step + 4, kToggleH);
    learn_->setBounds(col(2) + 6, yC - 3, c.getRight() - col(2) - 6, kToggleH + 6);
}
} // namespace racso
