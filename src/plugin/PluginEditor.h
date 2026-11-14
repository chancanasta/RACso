#pragma once

#include <functional>
#include <map>
#include <memory>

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

// The RACso panel. Everything is laid out once at PanelLayout::refW x refH inside `content_`,
// which is scaled as a whole with an AffineTransform, so text and vector chrome stay crisp at any
// size. The window keeps a 12:7 aspect (900x525 ... 3840x2240); MENU offers preset sizes, and a
// drag-resize is remembered too (Settings "uiScale", saved 500 ms after the last resize).
//
// Every parameter control is registered in controlsById() (parameter ID -> component), except the
// mod-matrix slots and macro assignments, which Task 16's popovers edit.
class RacsoEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    // settingsFileOverride: tests; empty -> the user's settings file.
    explicit RacsoEditor(RacsoProcessor& processor, juce::File settingsFileOverride = {});
    ~RacsoEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    // Resizes the window to scale x the reference size and stores the scale in Settings at once.
    void setUiScale(float scale);
    float contentScale() const noexcept { return contentScale_; }

    // Section builders call this for every control bound to a parameter.
    void registerControl(const juce::String& paramId, juce::Component& control);
    const std::map<juce::String, juce::Component*>& controlsById() const noexcept { return controlsById_; }
    int duplicateRegistrations() const noexcept { return duplicateRegistrations_; }

    // Hooks for the editors of later tasks (no-ops while unset).
    std::function<void()> onLcdClicked;          // Task 16: preset browser
    std::function<void()> onModMatrixClicked;    // Task 16: mod matrix editor
    std::function<void()> onMacroPanelClicked;   // Task 16: macro assignment panel

    // Harmonic editor overlay (Task 15): clicking an oscillator's wave display opens it for that
    // oscillator, inside the scaled panel over a dimming scrim (a click on the scrim, CLOSE or
    // Escape closes it). Opening it for the other oscillator replaces the open one.
    void openHarmonicEditor(int osc);
    void closeHarmonicEditor();
    HarmonicEditor* harmonicEditor() const noexcept; // nullptr while closed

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
    void showSaveAsDialog();
    void timerCallback() override; // debounced uiScale save
    void saveScale(float scale);

    RacsoProcessor& proc_;
    Settings settings_;
    RacsoLookAndFeel lnf_;
    juce::ComponentBoundsConstrainer constrainer_;
    std::map<juce::String, juce::Component*> controlsById_;
    int duplicateRegistrations_ = 0;
    std::unique_ptr<Panel> content_;
    std::unique_ptr<juce::AlertWindow> saveDialog_;
    std::unique_ptr<Scrim> harmonicOverlay_; // scrim + HarmonicEditor, child of content_
    float contentScale_ = 1.0f;
    float savedScale_ = 1.0f;   // the scale last written to (or read from) Settings
    float pendingScale_ = 1.0f; // the scale the debounce timer will write

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RacsoEditor)
};

} // namespace racso
