#include "ui/sections/SectionBase.h"

#include "ui/RacsoLookAndFeel.h"
#include "ui/Theme.h"

namespace racso
{
// Small text tab in the title row: dim when inactive, accent-coloured and underlined when current.
class SectionBase::TabButton final : public juce::Button
{
public:
    TabButton(const juce::String& name, juce::Colour accent) : juce::Button(name), accent_(accent)
    {
        setButtonText(name);
        setTitle(name);
        setClickingTogglesState(false);
    }

    static float preferredWidth(const juce::String& text) { return juce::GlyphArrangement::getStringWidth(font(), text) + 14.0f; }

    void paintButton(juce::Graphics& g, bool highlighted, bool) override
    {
        const auto b = getLocalBounds().toFloat();
        const bool on = getToggleState();
        if (on)
        {
            g.setColour(accent_.withAlpha(0.18f));
            g.fillRoundedRectangle(b.reduced(0.5f, 2.0f), 3.0f);
        }
        g.setFont(font());
        g.setColour(on ? accent_ : (highlighted ? theme::textMain : theme::textDim));
        g.drawText(getButtonText(), b, juce::Justification::centred, false);
    }

private:
    static juce::Font font() { return theme::ui(11.0f).withExtraKerningFactor(0.1f); }
    juce::Colour accent_;
};

SectionBase::SectionBase(juce::String title, juce::Colour accent) : title_(std::move(title)), accent_(accent)
{
    setTitle(title_);
}

SectionBase::~SectionBase() = default;

juce::Rectangle<int> SectionBase::content() const
{
    return getLocalBounds().withTrimmedTop(kTitleH + 2).reduced(kPad, 0).withTrimmedBottom(kPad);
}

void SectionBase::setTabs(const juce::StringArray& names)
{
    jassert(pages_.empty());
    for (int i = 0; i < names.size(); ++i)
    {
        auto pageComp = std::make_unique<juce::Component>();
        pageComp->setInterceptsMouseClicks(false, true);
        addChildComponent(*pageComp);
        pages_.push_back(std::move(pageComp));

        auto button = std::make_unique<TabButton>(names[i], accent_);
        button->onClick = [this, i] { setCurrentTab(i); };
        addAndMakeVisible(*button);
        tabButtons_.push_back(std::move(button));
    }
    setCurrentTab(0);
}

void SectionBase::setCurrentTab(int index)
{
    if (pages_.empty())
        return;
    currentTab_ = juce::jlimit(0, numTabs() - 1, index);
    for (int i = 0; i < numTabs(); ++i)
    {
        pages_[static_cast<size_t>(i)]->setVisible(i == currentTab_);
        tabButtons_[static_cast<size_t>(i)]->setToggleState(i == currentTab_, juce::dontSendNotification);
    }
    repaint();
}

void SectionBase::resized()
{
    // Tabs right-aligned in the title row.
    int x = getWidth() - 6;
    for (auto it = tabButtons_.rbegin(); it != tabButtons_.rend(); ++it)
    {
        const int w = juce::roundToInt(TabButton::preferredWidth((*it)->getButtonText()));
        x -= w;
        (*it)->setBounds(x, 4, w, kTitleH - 5);
    }
    for (auto& p : pages_)
        p->setBounds(getLocalBounds());
    layoutContent();
}

float SectionBase::titleRuleRight() const
{
    return tabButtons_.empty() ? -1.0f : static_cast<float>(tabButtons_.front()->getX()) - 6.0f;
}

void SectionBase::paint(juce::Graphics& g)
{
    RacsoLookAndFeel::drawSectionFrame(g, getLocalBounds().toFloat(), title_, accent_, titleRuleRight());
}

void SectionBase::mouseUp(const juce::MouseEvent& e)
{
    if (onTitleClicked && !e.mods.isPopupMenu() && e.getMouseDownY() < kTitleH && e.y < kTitleH && e.x >= 0 && e.x < getWidth())
        onTitleClicked();
}

Knob& SectionBase::addKnob(UiContext& ctx, const juce::String& paramId, const juce::String& label)
{
    auto& knob = own(std::make_unique<Knob>(accent_, label));
    knob.attach(ctx.apvts, paramId);
    knob.onTouch = ctx.touch;
    ctx.registerControl(paramId, knob);
    return knob;
}

Switch& SectionBase::addSwitch(UiContext& ctx, const juce::String& paramId, const juce::String& label)
{
    auto& sw = own(std::make_unique<Switch>(accent_, label));
    sw.attach(ctx.apvts, paramId);
    sw.onTouch = ctx.touch;
    ctx.registerControl(paramId, sw);
    return sw;
}

Stepper& SectionBase::addStepper(UiContext& ctx, const juce::String& paramId, const juce::String& caption)
{
    auto& st = own(std::make_unique<Stepper>(accent_, caption));
    st.attach(ctx.apvts, paramId);
    st.onTouch = ctx.touch;
    ctx.registerControl(paramId, st);
    return st;
}

void SectionBase::followBool(UiContext& ctx, const juce::String& paramId, std::function<void(bool)> fn)
{
    auto* param = ctx.apvts.getParameter(paramId);
    jassert(param != nullptr);
    if (param == nullptr)
        return;
    auto attachment = std::make_unique<juce::ParameterAttachment>(*param, [fn = std::move(fn)](float v) { fn(v >= 0.5f); });
    attachment->sendInitialUpdate();
    followers_.push_back(std::move(attachment));
}

void SectionBase::drawSubLabel(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text, juce::Colour colour)
{
    const auto font = theme::ui(10.5f).withExtraKerningFactor(0.14f);
    g.setFont(font);
    g.setColour(colour);
    const auto a = area.toFloat();
    const float w = juce::GlyphArrangement::getStringWidth(font, text);
    g.drawText(text, a, juce::Justification::centredLeft, false);
    if (a.getRight() > a.getX() + w + 8.0f)
    {
        g.setColour(colour.withAlpha(0.25f));
        g.fillRect(juce::Rectangle<float>(a.getX() + w + 6.0f, a.getCentreY(), a.getRight() - (a.getX() + w + 6.0f), 1.0f));
    }
}
} // namespace racso
