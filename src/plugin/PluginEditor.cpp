#include "PluginEditor.h"

#include "dsp/Params.h"
#include "plugin/PluginProcessor.h"
#include "ui/ModRings.h"
#include "ui/PanelLayout.h"
#include "ui/Theme.h"
#include "ui/popovers/HarmonicEditor.h"
#include "ui/popovers/MacroPanel.h"
#include "ui/popovers/ModMatrixPanel.h"
#include "ui/popovers/PatchBrowser.h"
#include "ui/popovers/PresetDialogs.h"
#include "ui/widgets/Knob.h"
#include "ui/sections/ArpSection.h"
#include "ui/sections/EnvSection.h"
#include "ui/sections/FilterSection.h"
#include "ui/sections/FxSection.h"
#include "ui/sections/HeaderBar.h"
#include "ui/sections/KeyboardStrip.h"
#include "ui/sections/LfoSection.h"
#include "ui/sections/MacroSection.h"
#include "ui/sections/MasterSection.h"
#include "ui/sections/MixSection.h"
#include "ui/sections/ModSection.h"
#include "ui/sections/OscSection.h"
#include "ui/sections/VoiceSection.h"

namespace racso
{

// ---------------------------------------------------------------------------------------------
// The panel at reference size (PanelLayout::refW x refH); the editor scales it as a whole.
class RacsoEditor::Panel final : public juce::Component
{
public:
    Panel(RacsoProcessor& proc, UiContext& ctx)
        : header(proc.presets()),
          osc1(ctx, proc.waveBank(), 1),
          osc2(ctx, proc.waveBank(), 2),
          mix(ctx),
          filter(ctx),
          env(ctx),
          lfo(ctx),
          arp(ctx, proc.chordMemory()),
          voice(ctx),
          mod(ctx),
          fx(ctx),
          macros(ctx),
          master(ctx),
          keyboard(proc)
    {
        setOpaque(true);
        // A learned chord is saved state that is not a parameter: tell the host when a learn ends.
        arp.onLearnEnded = [&proc] { proc.notifyNonParameterStateChanged(); };
        const std::pair<juce::Component*, SectionId> placed[] = {
            { &header, SectionId::Header }, { &osc1, SectionId::Osc1 },         { &osc2, SectionId::Osc2 },
            { &mix, SectionId::Mix },       { &filter, SectionId::Filter },     { &env, SectionId::Envelopes },
            { &lfo, SectionId::Lfo },       { &arp, SectionId::ArpChord },      { &voice, SectionId::VoiceGlide },
            { &mod, SectionId::ModMatrix }, { &fx, SectionId::Fx },             { &macros, SectionId::Macros },
            { &master, SectionId::Master }, { &keyboard, SectionId::Keyboard },
        };
        for (auto [component, id] : placed)
        {
            addAndMakeVisible(*component);
            component->setBounds(PanelLayout::section(id));
        }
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

        // Hairline under the header.
        const auto h = PanelLayout::section(SectionId::Header).toFloat();
        g.setColour(juce::Colours::white.withAlpha(0.06f));
        g.fillRect(juce::Rectangle<float>(h.getX(), h.getBottom() + 3.0f, h.getWidth(), 1.0f));
    }

    HeaderBar header;
    OscSection osc1, osc2;
    MixSection mix;
    FilterSection filter;
    EnvSection env;
    LfoSection lfo;
    ArpSection arp;
    VoiceSection voice;
    ModSection mod;
    FxSection fx;
    MacroSection macros;
    MasterSection master;
    KeyboardStrip keyboard;
};

// ---------------------------------------------------------------------------------------------
// Dims the panel behind an overlay card and hosts it centred (at the card's own size); a click on
// the dimmed area closes.
class RacsoEditor::Scrim final : public juce::Component
{
public:
    Scrim(std::unique_ptr<juce::Component> card, std::function<void()> onDismiss)
        : card_(std::move(card)), onDismiss_(std::move(onDismiss))
    {
        setInterceptsMouseClicks(true, true);
        addAndMakeVisible(*card_);
    }

    juce::Component& card() noexcept { return *card_; }

    void resized() override { card_->setBounds(card_->getBounds().withCentre(getLocalBounds().getCentre())); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colours::black.withAlpha(0.55f));
        // Soft shadow around the card.
        const auto c = card_->getBounds().toFloat();
        for (int i = 1; i <= 6; ++i)
        {
            g.setColour(juce::Colours::black.withAlpha(0.07f));
            g.fillRoundedRectangle(c.expanded(static_cast<float>(i) * 1.5f).translated(0.0f, 3.0f), 6.0f + static_cast<float>(i));
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.eventComponent == this && onDismiss_)
            onDismiss_(); // deletes this
    }

private:
    std::unique_ptr<juce::Component> card_;
    std::function<void()> onDismiss_;
};

// ---------------------------------------------------------------------------------------------

RacsoEditor::RacsoEditor(RacsoProcessor& processor, juce::File settingsFileOverride)
    : AudioProcessorEditor(processor), proc_(processor), settings_(std::move(settingsFileOverride))
{
    setLookAndFeel(&lnf_);

    UiContext ctx { proc_.apvts, [this](const juce::String& id, juce::Component& c) { registerControl(id, c); },
                    [this](const juce::String& name, const juce::String& value)
                    {
                        if (content_ != nullptr)
                            content_->header.lcd().showValue(name, value);
                    } };
    content_ = std::make_unique<Panel>(proc_, ctx);
    content_->setBounds(0, 0, PanelLayout::refW, PanelLayout::refH);
    addAndMakeVisible(*content_);

    dialogs_ = std::make_unique<PresetDialogs>(proc_.presets(), *this, lnf_);
    dialogs_->onMessage = [this](const juce::String& title, const juce::String& text)
    {
        if (content_ != nullptr)
            content_->header.lcd().showValue(title, text);
    };
    dialogs_->onPresetsChanged = [this]
    {
        if (content_ != nullptr)
            content_->header.refreshPatch(true);
        if (auto* browser = patchBrowser())
            browser->refresh();
    };

    // Header and overlay hooks.
    auto& panel = *content_;
    panel.header.onMenu = [this] { showMainMenu(); };
    panel.header.onSave = [this] { savePreset(); };
    onLcdClicked = [this] { openPatchBrowser(); };
    onModMatrixClicked = [this] { openModMatrix(); };
    onMacroPanelClicked = [this] { openMacroPanel(); };
    panel.header.onLcdClicked = [this]
    {
        if (onLcdClicked)
            onLcdClicked();
    };
    for (auto* osc : { &panel.osc1, &panel.osc2 })
        osc->onWaveDisplayClicked = [this, n = osc == &panel.osc1 ? 1 : 2] { openHarmonicEditor(n); };
    const auto modClicked = [this]
    {
        if (onModMatrixClicked)
            onModMatrixClicked();
    };
    panel.mod.onClicked = modClicked;
    panel.mod.onTitleClicked = modClicked;
    const auto macroClicked = [this]
    {
        if (onMacroPanelClicked)
            onMacroPanelClicked();
    };
    panel.macros.onTitleClicked = macroClicked;
    panel.macros.onSummaryClicked = macroClicked;

    // Knob context menus (MIDI learn, reset, copy / paste) and modulation rings.
    for (const auto& [id, control] : controlsById_)
        if (auto* knob = dynamic_cast<Knob*>(control))
            knob->onContextMenu = [this, paramId = id, knob] { showKnobMenu(paramId, *knob); };
    modRings_ = std::make_unique<ModRings>(proc_.apvts, controlsById_);
    tooltips_ = std::make_unique<juce::TooltipWindow>(this, 500);
    learnPoll_.startTimerHz(10);

    constrainer_.setFixedAspectRatio(static_cast<double>(PanelLayout::refW) / PanelLayout::refH);
    constrainer_.setSizeLimits(kMinW, kMinH, kMaxW, kMaxH);
    setConstrainer(&constrainer_);
    setResizable(true, true);

    const double saved = settings_.get("uiScale", 1.0);
    const float scale = juce::jlimit(static_cast<float>(kMinW) / PanelLayout::refW, static_cast<float>(kMaxW) / PanelLayout::refW,
                                     std::isfinite(saved) ? static_cast<float>(saved) : 1.0f);
    savedScale_ = scale;
    setSize(juce::roundToInt(PanelLayout::refW * scale), juce::roundToInt(PanelLayout::refH * scale));
}

RacsoEditor::~RacsoEditor()
{
    if (isTimerRunning()) // a drag-resize is waiting for its debounced save
        saveScale(pendingScale_);
    stopTimer();
    learnPoll_.stopTimer();
    overlay_.reset(); // the preset browser refers to dialogs_
    dialogs_.reset();
    modRings_.reset();
    tooltips_.reset();
    setConstrainer(nullptr); // the constrainer is a member: detach it before members die
    content_.reset();
    setLookAndFeel(nullptr);
}

HeaderBar& RacsoEditor::header() noexcept { return content_->header; }
KeyboardStrip& RacsoEditor::keyboard() noexcept { return content_->keyboard; }
juce::Component& RacsoEditor::panel() noexcept { return *content_; }

void RacsoEditor::showOverlay(std::unique_ptr<juce::Component> card, juce::Component& focus)
{
    closeOverlay();
    // The card / scrim call closeOverlay from inside their own event handlers and are deleted there;
    // JUCE buttons, mouse and key dispatch check for deletion after invoking a handler.
    overlay_ = std::make_unique<Scrim>(std::move(card), [this] { closeOverlay(); });
    overlay_->setBounds(content_->getLocalBounds());
    content_->addAndMakeVisible(*overlay_);
    overlay_->toFront(false);
    if (isShowing())
        focus.grabKeyboardFocus(); // Escape closes
}

template <typename T>
T* RacsoEditor::overlayAs() const noexcept
{
    return overlay_ != nullptr ? dynamic_cast<T*>(&overlay_->card()) : nullptr;
}

void RacsoEditor::openHarmonicEditor(int osc)
{
    auto card = std::make_unique<HarmonicEditor>(proc_, osc);
    card->setSize(HarmonicEditor::kPrefW, HarmonicEditor::kPrefH);
    card->onClose = [this] { closeOverlay(); };
    auto& ref = *card;
    showOverlay(std::move(card), ref);
}

void RacsoEditor::openModMatrix()
{
    auto card = std::make_unique<ModMatrixPanel>(proc_.apvts);
    card->onClose = [this] { closeOverlay(); };
    auto& ref = *card;
    showOverlay(std::move(card), ref);
}

void RacsoEditor::openMacroPanel()
{
    auto card = std::make_unique<MacroPanel>(proc_.apvts);
    card->onClose = [this] { closeOverlay(); };
    auto& ref = *card;
    showOverlay(std::move(card), ref);
}

void RacsoEditor::openPatchBrowser()
{
    auto card = std::make_unique<PatchBrowser>(proc_.presets(), *dialogs_);
    card->onClose = [this] { closeOverlay(); };
    card->onPresetLoaded = [this]
    {
        if (content_ != nullptr)
            content_->header.refreshPatch(true);
    };
    auto& ref = *card;
    showOverlay(std::move(card), ref.searchBox());
}

void RacsoEditor::closeOverlay() { overlay_.reset(); }

void RacsoEditor::closeHarmonicEditor()
{
    if (harmonicEditor() != nullptr)
        closeOverlay();
}

HarmonicEditor* RacsoEditor::harmonicEditor() const noexcept { return overlayAs<HarmonicEditor>(); }
ModMatrixPanel* RacsoEditor::modMatrixPanel() const noexcept { return overlayAs<ModMatrixPanel>(); }
MacroPanel* RacsoEditor::macroPanel() const noexcept { return overlayAs<MacroPanel>(); }
PatchBrowser* RacsoEditor::patchBrowser() const noexcept { return overlayAs<PatchBrowser>(); }

// ---------------------------------------------------------------------------------------------
// Knob context menu and MIDI learn feedback

juce::PopupMenu RacsoEditor::createKnobMenu(const juce::String& paramId)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&lnf_);
    auto& learn = proc_.midiLearn();
    if (auto* p = proc_.apvts.getParameter(paramId))
        menu.addSectionHeader(p->getName(64));
    if (learn.armedParam() == paramId)
        menu.addItem(static_cast<int>(KnobMenu::CancelLearn), "Cancel MIDI Learn");
    else
        menu.addItem(static_cast<int>(KnobMenu::Learn), "Learn MIDI CC");
    if (const auto m = learn.mappingFor(paramId))
        menu.addItem(static_cast<int>(KnobMenu::ClearCC), "Clear MIDI CC (CC" + juce::String(m->cc) + ")");
    menu.addSeparator();
    menu.addItem(static_cast<int>(KnobMenu::Reset), "Reset to default");
    menu.addItem(static_cast<int>(KnobMenu::Copy), "Copy value");
    menu.addItem(static_cast<int>(KnobMenu::Paste), "Paste value", valueClipboard_.has_value());
    return menu;
}

void RacsoEditor::showKnobMenu(const juce::String& paramId, juce::Component& knob)
{
    createKnobMenu(paramId).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&knob),
                                          [safe = juce::Component::SafePointer<RacsoEditor>(this), paramId](int result)
                                          {
                                              if (safe != nullptr && result > 0)
                                                  safe->knobMenuAction(paramId, static_cast<KnobMenu>(result));
                                          });
}

void RacsoEditor::knobMenuAction(const juce::String& paramId, KnobMenu action)
{
    auto* param = proc_.apvts.getParameter(paramId);
    if (param == nullptr)
        return;
    const auto setNormalised = [param](float v)
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, v));
        param->endChangeGesture();
    };
    switch (action)
    {
        case KnobMenu::Learn: proc_.midiLearn().arm(paramId); break;
        case KnobMenu::CancelLearn: proc_.midiLearn().disarm(); break;
        case KnobMenu::ClearCC:
            proc_.midiLearn().clear(paramId);
            content_->header.lcd().showValue(param->getName(64), "MIDI CC cleared");
            break;
        case KnobMenu::Reset: setNormalised(param->getDefaultValue()); break;
        case KnobMenu::Copy: valueClipboard_ = param->getValue(); break;
        case KnobMenu::Paste:
            if (valueClipboard_)
                setNormalised(*valueClipboard_);
            break;
    }
    refreshLearnState();
}

void RacsoEditor::refreshLearnState()
{
    auto& learn = proc_.midiLearn();
    auto& lcd = content_->header.lcd();
    const auto armed = learn.armedParam();
    if (armed.isNotEmpty())
    {
        const auto* p = proc_.apvts.getParameter(armed);
        lcd.setBanner(juce::String::fromUTF8("LEARNING\xe2\x80\xa6"), (p != nullptr ? p->getName(64) : armed) + ": move a controller");
        lastArmed_ = armed;
        learnReportTicks_ = kLearnReportTicks;
        return;
    }
    lcd.clearBanner();
    if (lastArmed_.isEmpty())
        return;
    // The capture happened (or the learn was cancelled): report the new mapping once the processor's
    // timer has installed it; give up after a few polls (a cancelled learn installs nothing).
    if (const auto m = learn.mappingFor(lastArmed_))
    {
        if (const auto* p = proc_.apvts.getParameter(lastArmed_))
            lcd.showValue(p->getName(64), "CC" + juce::String(m->cc) + " (ch " + juce::String(m->channel) + ")");
        lastArmed_.clear();
    }
    else if (--learnReportTicks_ <= 0)
    {
        lastArmed_.clear();
    }
}

void RacsoEditor::registerControl(const juce::String& paramId, juce::Component& control)
{
    jassert(proc_.apvts.getParameter(paramId) != nullptr); // unknown parameter ID
    if (!controlsById_.emplace(paramId, &control).second)
    {
        jassertfalse; // two controls for one parameter
        ++duplicateRegistrations_;
    }
}

void RacsoEditor::paint(juce::Graphics& g)
{
    // Visible only around the panel when a host imposes a size off the 12:7 aspect.
    g.fillAll(theme::face);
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

    // Remember a drag-resize, but only once the user has stopped dragging (never per resized()).
    if (std::abs(s - savedScale_) > 0.002f)
    {
        pendingScale_ = s;
        startTimer(kScaleSaveDelayMs); // restarts on every resize
    }
    else
    {
        stopTimer();
    }
}

void RacsoEditor::timerCallback()
{
    stopTimer();
    saveScale(pendingScale_);
}

void RacsoEditor::saveScale(float scale)
{
    settings_.set("uiScale", static_cast<double>(scale));
    settings_.save();
    savedScale_ = scale;
}

void RacsoEditor::setUiScale(float scale)
{
    saveScale(scale);
    setSize(juce::roundToInt(PanelLayout::refW * scale), juce::roundToInt(PanelLayout::refH * scale));
}

juce::PopupMenu RacsoEditor::createMainMenu()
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
    // Standalone app only (a plug-in's audio / MIDI belong to its host): the app installs the handler
    // that opens its audio settings dialog.
    if (juce::JUCEApplicationBase::isStandaloneApp() && audioSettingsHandler)
    {
        menu.addSeparator();
        menu.addItem("Audio/MIDI Settings...",
                     []
                     {
                         if (audioSettingsHandler)
                             audioSettingsHandler();
                     });
    }
    return menu;
}

void RacsoEditor::showMainMenu()
{
    createMainMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&content_->header.menuButton()));
}

void RacsoEditor::savePreset() { dialogs_->saveCurrent(); }

} // namespace racso
