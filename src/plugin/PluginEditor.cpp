#include "PluginEditor.h"

#include "dsp/Params.h"
#include "plugin/PluginProcessor.h"
#include "ui/PanelLayout.h"
#include "ui/Theme.h"
#include "ui/popovers/HarmonicEditor.h"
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
// Dims the panel behind an overlay card and hosts it centred; a click on the dimmed area closes.
class RacsoEditor::Scrim final : public juce::Component
{
public:
    Scrim(std::unique_ptr<HarmonicEditor> card, std::function<void()> onDismiss)
        : card_(std::move(card)), onDismiss_(std::move(onDismiss))
    {
        setInterceptsMouseClicks(true, true);
        addAndMakeVisible(*card_);
    }

    HarmonicEditor& card() noexcept { return *card_; }

    void resized() override
    {
        card_->setBounds(juce::Rectangle<int>(HarmonicEditor::kPrefW, HarmonicEditor::kPrefH).withCentre(getLocalBounds().getCentre()));
    }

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
    std::unique_ptr<HarmonicEditor> card_;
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

    // Header and hooks for the editors of later tasks.
    auto& panel = *content_;
    panel.header.onMenu = [this] { showMainMenu(); };
    panel.header.onSave = [this] { savePreset(); };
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
    saveDialog_.reset();
    harmonicOverlay_.reset();
    setConstrainer(nullptr); // the constrainer is a member: detach it before members die
    content_.reset();
    setLookAndFeel(nullptr);
}

HeaderBar& RacsoEditor::header() noexcept { return content_->header; }
KeyboardStrip& RacsoEditor::keyboard() noexcept { return content_->keyboard; }
juce::Component& RacsoEditor::panel() noexcept { return *content_; }

void RacsoEditor::openHarmonicEditor(int osc)
{
    closeHarmonicEditor();
    auto card = std::make_unique<HarmonicEditor>(proc_, osc);
    // The card / scrim call this from inside their own event handlers and are deleted there; JUCE
    // buttons, mouse and key dispatch check for deletion after invoking a handler.
    card->onClose = [this] { closeHarmonicEditor(); };
    harmonicOverlay_ = std::make_unique<Scrim>(std::move(card), [this] { closeHarmonicEditor(); });
    harmonicOverlay_->setBounds(content_->getLocalBounds());
    content_->addAndMakeVisible(*harmonicOverlay_);
    harmonicOverlay_->toFront(false);
    if (isShowing())
        harmonicOverlay_->card().grabKeyboardFocus(); // Escape closes
}

void RacsoEditor::closeHarmonicEditor() { harmonicOverlay_.reset(); }

HarmonicEditor* RacsoEditor::harmonicEditor() const noexcept
{
    return harmonicOverlay_ != nullptr ? &harmonicOverlay_->card() : nullptr;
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
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&content_->header.menuButton()));
}

void RacsoEditor::savePreset()
{
    auto& presets = proc_.presets();
    const int index = presets.current();
    if (index >= 0 && index < presets.size() && !presets.at(index).factory)
    {
        const auto info = presets.at(index); // copy: saveUser() rescans the list
        const bool ok = presets.saveUser(info.name, info.category);
        content_->header.refreshPatch(true);
        content_->header.lcd().showValue(ok ? "Saved" : "Save failed", info.name);
        return;
    }
    showSaveAsDialog();
}

void RacsoEditor::showSaveAsDialog()
{
    auto& presets = proc_.presets();
    const auto category = presets.currentCategory();
    saveDialog_ = std::make_unique<juce::AlertWindow>("Save Preset", "Save the current sound as a user preset.",
                                                      juce::MessageBoxIconType::NoIcon, this);
    saveDialog_->setLookAndFeel(&lnf_);
    saveDialog_->addTextEditor("name", presets.currentName().isNotEmpty() ? presets.currentName() : juce::String("New Preset"), "Name");
    saveDialog_->addTextEditor("category", category.isNotEmpty() && category != "Factory" ? category : juce::String("User"), "Category");
    saveDialog_->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    saveDialog_->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    saveDialog_->enterModalState(true, juce::ModalCallbackFunction::create(
                                           [safe = juce::Component::SafePointer<RacsoEditor>(this)](int result)
                                           {
                                               if (safe == nullptr || safe->saveDialog_ == nullptr)
                                                   return;
                                               const auto name = safe->saveDialog_->getTextEditorContents("name").trim();
                                               const auto cat = safe->saveDialog_->getTextEditorContents("category").trim();
                                               safe->saveDialog_.reset();
                                               if (result != 1 || name.isEmpty())
                                                   return;
                                               const bool ok = safe->proc_.presets().saveUser(name, cat.isNotEmpty() ? cat : "User");
                                               safe->content_->header.refreshPatch(true);
                                               safe->content_->header.lcd().showValue(ok ? "Saved" : "Save failed", name);
                                           }),
                                 false);
}

} // namespace racso
