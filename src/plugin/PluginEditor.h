#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "plugin/Settings.h"
#include "ui/RacsoLookAndFeel.h"

namespace racso
{

class RacsoProcessor;
class HarmonicEditor;
class HeaderBar;
class KeyboardStrip;
class MacroPanel;
class ModMatrixPanel;
class ModRings;
class PatchBrowser;
class PresetDialogs;

// The RACso panel. Everything is laid out once at PanelLayout::refW x refH inside `content_`,
// which is scaled as a whole with an AffineTransform, so text and vector chrome stay crisp at any
// size. The window keeps a 12:7 aspect (900x525 ... 3840x2240); MENU offers preset sizes, and a
// drag-resize is remembered too (Settings "uiScale", saved 500 ms after the last resize).
//
// Every parameter control is registered in controlsById() (parameter ID -> component), except the
// mod-matrix slots and macro assignments, which the overlay panels edit.
//
// Overlays (Tasks 15-16): the harmonic editor, the mod matrix panel (MOD MATRIX section), the macro
// panel (MACROS title / summaries) and the preset browser (LCD) open as a card inside the scaled panel
// over a dimming scrim; a click on the scrim, CLOSE or Escape closes it, and opening one replaces any
// other. Every knob has a context menu (MIDI learn / clear, reset, copy / paste value); the LCD shows
// "LEARNING…" while a MIDI learn is armed. Knob modulation rings follow the matrix and macros
// (ModRings).
class RacsoEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    // settingsFileOverride: tests; empty -> the user's settings file.
    explicit RacsoEditor(RacsoProcessor& processor, juce::File settingsFileOverride = {});
    ~RacsoEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    // MENU contents. "Audio/MIDI Settings..." is present only when this is the standalone app
    // (juce::JUCEApplicationBase::isStandaloneApp()) and audioSettingsHandler is set.
    juce::PopupMenu createMainMenu();
    // Set by the standalone app (StandaloneApp.cpp) to open its audio / MIDI settings dialog; never
    // set in a plug-in, whose audio belongs to the host.
    static inline std::function<void()> audioSettingsHandler;

    // Resizes the window to scale x the reference size and stores the scale in Settings at once.
    void setUiScale(float scale);
    float contentScale() const noexcept { return contentScale_; }

    // Section builders call this for every control bound to a parameter.
    void registerControl(const juce::String& paramId, juce::Component& control);
    const std::map<juce::String, juce::Component*>& controlsById() const noexcept { return controlsById_; }
    int duplicateRegistrations() const noexcept { return duplicateRegistrations_; }

    // What the LCD / MOD MATRIX / MACROS clicks do (set by the constructor to open the preset browser,
    // the mod matrix panel and the macro panel; replaceable).
    std::function<void()> onLcdClicked;
    std::function<void()> onModMatrixClicked;
    std::function<void()> onMacroPanelClicked;

    // Overlays (one at a time; each open* replaces whatever is open). The accessors return nullptr
    // unless that overlay is the open one.
    void openHarmonicEditor(int osc); // clicking an oscillator's wave display
    void openModMatrix();
    void openMacroPanel();
    void openPatchBrowser();
    void closeOverlay();
    void closeHarmonicEditor(); // closes the overlay if it is the harmonic editor
    HarmonicEditor* harmonicEditor() const noexcept;
    ModMatrixPanel* modMatrixPanel() const noexcept;
    MacroPanel* macroPanel() const noexcept;
    PatchBrowser* patchBrowser() const noexcept;

    // Knob context menu.
    enum class KnobMenu { Learn = 1, CancelLearn, ClearCC, Reset, Copy, Paste };
    juce::PopupMenu createKnobMenu(const juce::String& paramId);
    void knobMenuAction(const juce::String& paramId, KnobMenu);
    // Shows / clears "LEARNING…" on the LCD and reports a finished learn (a 10 Hz timer calls this).
    void refreshLearnState();

    ModRings& modRings() noexcept { return *modRings_; }
    PresetDialogs& presetDialogs() noexcept { return *dialogs_; }

    HeaderBar& header() noexcept;
    KeyboardStrip& keyboard() noexcept;
    juce::Component& panel() noexcept;

    // SAVE: overwrite the current user preset, or ask for a name and category (factory / unsaved).
    void savePreset();

    static constexpr float kMenuScales[] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    static constexpr int kMinW = 900, kMinH = 525, kMaxW = 3840, kMaxH = 2240;
    static constexpr int kScaleSaveDelayMs = 500;

private:
    class Panel;
    class Scrim;

    void showMainMenu();
    void showOverlay(std::unique_ptr<juce::Component> card, juce::Component& focus);
    template <typename T>
    T* overlayAs() const noexcept;
    void showKnobMenu(const juce::String& paramId, juce::Component& knob);
    void timerCallback() override; // debounced uiScale save
    void saveScale(float scale);

    RacsoProcessor& proc_;
    Settings settings_;
    RacsoLookAndFeel lnf_;
    juce::ComponentBoundsConstrainer constrainer_;
    std::map<juce::String, juce::Component*> controlsById_;
    int duplicateRegistrations_ = 0;
    std::unique_ptr<Panel> content_;
    std::unique_ptr<PresetDialogs> dialogs_;
    std::unique_ptr<Scrim> overlay_; // scrim + card, child of content_
    std::unique_ptr<ModRings> modRings_;
    std::unique_ptr<juce::TooltipWindow> tooltips_;
    juce::TimedCallback learnPoll_ { [this] { refreshLearnState(); } };
    juce::String lastArmed_;   // the armed parameter, kept until its new mapping is reported
    int learnReportTicks_ = 0; // polls left to wait for that mapping
    static constexpr int kLearnReportTicks = 5;
    static inline std::optional<float> valueClipboard_; // "Copy value": a normalised value (message thread)
    float contentScale_ = 1.0f;
    float savedScale_ = 1.0f;   // the scale last written to (or read from) Settings
    float pendingScale_ = 1.0f; // the scale the debounce timer will write

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RacsoEditor)
};

} // namespace racso
