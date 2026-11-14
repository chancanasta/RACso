#include "PluginEditor.h"

#include "dsp/Params.h"
#include "plugin/PluginProcessor.h"
#include "ui/PanelLayout.h"
#include "ui/Theme.h"

namespace racso
{

juce::AudioProcessorEditor* RacsoProcessor::createEditor() { return new RacsoEditor(*this); }

// ---------------------------------------------------------------------------------------------
// Header button: dark rounded key with a text caption or a vector arrow.
class RacsoEditor::HeaderButton final : public juce::Button
{
public:
    enum class Glyph { Text, Prev, Next };

    HeaderButton(const juce::String& name, Glyph glyph) : juce::Button(name), glyph_(glyph)
    {
        setButtonText(name);
        setTitle(name);
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        auto& lnf = getLookAndFeel();
        lnf.drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId), highlighted, down);

        const auto b = getLocalBounds().toFloat().translated(0.0f, down ? 1.0f : 0.0f);
        g.setColour(theme::textMain);
        if (glyph_ == Glyph::Text)
        {
            g.setFont(theme::ui(13.0f).withExtraKerningFactor(0.1f));
            g.drawText(getButtonText(), b, juce::Justification::centred, false);
            return;
        }

        const auto c = b.getCentre();
        const float s = b.getHeight() * 0.2f;
        juce::Path tri;
        if (glyph_ == Glyph::Prev)
            tri.addTriangle(c.x - s, c.y, c.x + s * 0.8f, c.y - s, c.x + s * 0.8f, c.y + s);
        else
            tri.addTriangle(c.x + s, c.y, c.x - s * 0.8f, c.y - s, c.x - s * 0.8f, c.y + s);
        g.fillPath(tri);
    }

private:
    Glyph glyph_;
};

// ---------------------------------------------------------------------------------------------
// The panel at reference size (PanelLayout::refW x refH); the editor scales it as a whole.
class RacsoEditor::Panel final : public juce::Component
{
public:
    Panel()
        : prev("Previous", HeaderButton::Glyph::Prev),
          next("Next", HeaderButton::Glyph::Next),
          save("SAVE", HeaderButton::Glyph::Text),
          menu("MENU", HeaderButton::Glyph::Text)
    {
        setOpaque(true);
        for (auto* c : std::initializer_list<juce::Component*> { &lcd, &prev, &next, &save, &menu })
            addAndMakeVisible(c);
        layoutHeader();
    }

    void paint(juce::Graphics& g) override
    {
        const auto all = getLocalBounds().toFloat();

        // Matte face with a slight top-down falloff.
        juce::ColourGradient face(theme::face.brighter(0.05f), 0.0f, 0.0f, theme::face.darker(0.2f), 0.0f, all.getBottom(), false);
        g.setGradientFill(face);
        g.fillRect(all);

        constexpr auto cw = static_cast<float>(PanelLayout::cheekW);
        RacsoLookAndFeel::drawCheek(g, all.withWidth(cw), true);
        RacsoLookAndFeel::drawCheek(g, all.withLeft(all.getRight() - cw), false);

        paintHeader(g);
        for (auto id : kFramedSections)
            RacsoLookAndFeel::drawSectionFrame(g, PanelLayout::section(id).toFloat(), PanelLayout::title(id), PanelLayout::accent(id));
    }

    Lcd lcd;
    HeaderButton prev, next, save, menu;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<Switch>> switches;
    std::vector<std::unique_ptr<Wheel>> wheels;

private:
    static constexpr float kWordmarkW = 150.0f;

    void layoutHeader()
    {
        const auto h = PanelLayout::section(SectionId::Header);
        lcd.setBounds(h.getX() + static_cast<int>(kWordmarkW) + 14, h.getY() + 5, 340, h.getHeight() - 10);

        constexpr int bh = 28, gapX = 6;
        const int by = h.getCentreY() - bh / 2;
        int x = h.getRight();
        for (auto [button, w] : { std::pair { &menu, 68 }, std::pair { &save, 64 }, std::pair { &next, 34 }, std::pair { &prev, 34 } })
        {
            x -= w;
            button->setBounds(x, by, w, bh);
            x -= gapX;
        }
    }

    void paintHeader(juce::Graphics& g)
    {
        const auto h = PanelLayout::section(SectionId::Header).toFloat();

        // Wordmark: Righteous, brushed-silver fill over a soft shadow.
        const auto font = theme::wordmark(44.0f);
        const auto area = h.withWidth(kWordmarkW).withTrimmedLeft(2.0f);
        g.setFont(font);
        g.setColour(juce::Colours::black.withAlpha(0.7f));
        g.drawText("RACso", area.translated(1.0f, 2.0f), juce::Justification::centredLeft, false);
        juce::ColourGradient silver(juce::Colour(0xfff2f3f5), 0.0f, area.getY() + 8.0f, juce::Colour(0xff9ba1a8), 0.0f,
                                    area.getBottom() - 8.0f, false);
        g.setGradientFill(silver);
        g.drawText("RACso", area, juce::Justification::centredLeft, false);

        // Caption between the LCD and the buttons.
        const float captionX = static_cast<float>(lcd.getRight()) + 18.0f;
        const float captionR = static_cast<float>(prev.getX()) - 18.0f;
        if (captionR > captionX)
        {
            g.setFont(theme::ui(11.0f).withExtraKerningFactor(0.25f));
            g.setColour(theme::textDim);
            g.drawText("POLYPHONIC SYNTHESIZER", juce::Rectangle<float>(captionX, h.getY(), captionR - captionX, h.getHeight()),
                       juce::Justification::centredRight, false);
        }

        // Hairline under the header.
        g.setColour(juce::Colours::white.withAlpha(0.06f));
        g.fillRect(juce::Rectangle<float>(h.getX(), h.getBottom() + 3.0f, h.getWidth(), 1.0f));
    }
};

// ---------------------------------------------------------------------------------------------

RacsoEditor::RacsoEditor(RacsoProcessor& processor, juce::File settingsFileOverride)
    : AudioProcessorEditor(processor), proc_(processor), settings_(std::move(settingsFileOverride))
{
    setLookAndFeel(&lnf_);

    content_ = std::make_unique<Panel>();
    content_->setBounds(0, 0, PanelLayout::refW, PanelLayout::refH);
    addAndMakeVisible(*content_);

    auto& presets = proc_.presets();
    content_->lcd.showPatch(presets.currentName(), presets.current(), presets.currentCategory());
    content_->menu.onClick = [this] { showMainMenu(); };
    // ◄ ► and SAVE are wired to the preset manager with the full panel (Task 14).

    addDemoControls();

    constrainer_.setFixedAspectRatio(static_cast<double>(PanelLayout::refW) / PanelLayout::refH);
    constrainer_.setSizeLimits(kMinW, kMinH, kMaxW, kMaxH);
    setConstrainer(&constrainer_);
    setResizable(true, true);

    const double saved = settings_.get("uiScale", 1.0);
    const float scale = juce::jlimit(static_cast<float>(kMinW) / PanelLayout::refW, static_cast<float>(kMaxW) / PanelLayout::refW,
                                     std::isfinite(saved) ? static_cast<float>(saved) : 1.0f);
    setSize(juce::roundToInt(PanelLayout::refW * scale), juce::roundToInt(PanelLayout::refH * scale));
}

RacsoEditor::~RacsoEditor()
{
    content_.reset();
    setLookAndFeel(nullptr);
}

void RacsoEditor::resized()
{
    if (content_ == nullptr)
        return;
    const float s = PanelLayout::scaleFor(getWidth(), getHeight());
    // Centre if the host ever imposes a size off the 12:7 aspect.
    const float dx = (static_cast<float>(getWidth()) - PanelLayout::refW * s) * 0.5f;
    const float dy = (static_cast<float>(getHeight()) - PanelLayout::refH * s) * 0.5f;
    content_->setTransform(juce::AffineTransform::scale(s).translated(dx, dy));
    contentScale_ = s;
}

void RacsoEditor::setUiScale(float scale)
{
    settings_.set("uiScale", static_cast<double>(scale));
    settings_.save();
    setSize(juce::roundToInt(PanelLayout::refW * scale), juce::roundToInt(PanelLayout::refH * scale));
}

void RacsoEditor::showMainMenu()
{
    juce::PopupMenu sizes;
    for (const float s : kMenuScales)
    {
        const bool current = std::abs(s - contentScale_) < 0.01f;
        sizes.addItem(juce::String(juce::roundToInt(s * 100.0f)) + "%", true, current,
                      [safe = juce::Component::SafePointer<RacsoEditor>(this), s]
                      {
                          if (safe != nullptr)
                              safe->setUiScale(s);
                      });
    }

    juce::PopupMenu menu;
    menu.setLookAndFeel(&lnf_);
    menu.addSectionHeader("RACso");
    menu.addSubMenu("UI Size", sizes);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&content_->menu));
}

// Sample controls so the look can be judged; Task 14 replaces them with the full sections.
void RacsoEditor::addDemoControls()
{
    auto& panel = *content_;
    auto& apvts = proc_.apvts;
    const auto toLcd = [this](const juce::String& name, const juce::String& value) { content_->lcd.showValue(name, value); };

    constexpr int kw = 56, kh = 56 + Knob::kLabelHeight, step = kw + 6;
    const auto addKnob = [&](SectionId id, int slot, const juce::String& paramId, const juce::String& label)
    {
        const auto r = PanelLayout::section(id);
        auto knob = std::make_unique<Knob>(PanelLayout::accent(id), label);
        knob->attach(apvts, paramId);
        knob->onTouch = toLcd;
        knob->setBounds(r.getX() + 12 + slot * step, r.getY() + 30, kw, kh);
        panel.addAndMakeVisible(*knob);
        panel.knobs.push_back(std::move(knob));
        return panel.knobs.back().get();
    };
    const auto addSwitch = [&](SectionId id, int x, const juce::String& paramId, const juce::String& label)
    {
        const auto r = PanelLayout::section(id);
        auto sw = std::make_unique<Switch>(PanelLayout::accent(id), label);
        sw->attach(apvts, paramId);
        sw->onTouch = toLcd;
        sw->setBounds(r.getX() + x, r.getY() + 30, 64, 15 + 15 * sw->numPositions());
        panel.addAndMakeVisible(*sw);
        panel.switches.push_back(std::move(sw));
    };

    addKnob(SectionId::Osc1, 0, pid::osc1Shape, "SHAPE");
    addKnob(SectionId::Osc1, 1, pid::osc1Pw, "PW");
    addKnob(SectionId::Osc2, 0, pid::osc2Shape, "SHAPE");
    addKnob(SectionId::Osc2, 1, pid::osc2Fine, "FINE");
    addKnob(SectionId::Mix, 0, pid::mixBalance, "BALANCE");
    auto* cutoff = addKnob(SectionId::Filter, 0, pid::fltCutoff, "CUTOFF");
    cutoff->setModulationAmount(0.2f); // demonstrates the modulation ring
    addKnob(SectionId::Filter, 1, pid::fltRes, "RES");
    addSwitch(SectionId::Filter, 12 + 2 * step + 8, pid::fltMode, "MODE");
    addKnob(SectionId::Envelopes, 0, pid::aenvAttack, "ATTACK");
    addKnob(SectionId::Envelopes, 1, pid::aenvDecay, "DECAY");
    addKnob(SectionId::Envelopes, 2, pid::aenvSustain, "SUSTAIN");
    addKnob(SectionId::Envelopes, 3, pid::aenvRelease, "RELEASE");
    addKnob(SectionId::Lfo, 0, pid::lfo(1, "rate"), "RATE");
    addKnob(SectionId::ArpChord, 0, pid::arpGate, "GATE");
    addKnob(SectionId::VoiceGlide, 0, pid::glideTime, "GLIDE");
    addKnob(SectionId::Fx, 0, pid::reverbMix, "REVERB");
    addSwitch(SectionId::Fx, 12 + step + 8, pid::reverbOn, "REVERB");

    // Macros: four knobs in a row after the section label.
    const auto macros = PanelLayout::section(SectionId::Macros);
    for (int m = 1; m <= 4; ++m)
    {
        auto knob = std::make_unique<Knob>(theme::neutral, "MACRO " + juce::String(m));
        knob->attach(apvts, pid::macro(m));
        knob->onTouch = toLcd;
        knob->setBounds(macros.getX() + 120 + (m - 1) * 84, macros.getY() + 6, 64, 50 + Knob::kLabelHeight);
        panel.addAndMakeVisible(*knob);
        panel.knobs.push_back(std::move(knob));
    }

    // Pitch and mod wheels at the left of the keyboard strip (the keys arrive in Task 14).
    const auto keys = PanelLayout::section(SectionId::Keyboard);
    int wx = keys.getX() + 14;
    for (auto kind : { Wheel::Kind::Pitch, Wheel::Kind::Mod })
    {
        auto wheel = std::make_unique<Wheel>(kind);
        wheel->setBounds(wx, keys.getY() + 28, 24, keys.getHeight() - 38);
        panel.addAndMakeVisible(*wheel);
        panel.wheels.push_back(std::move(wheel));
        wx += 34;
    }
}

} // namespace racso
