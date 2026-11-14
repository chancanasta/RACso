#pragma once

#include <functional>
#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

namespace racso
{
class PresetManager;

// The preset dialogs shared by the header's SAVE button and the preset browser: Save As (name +
// category), overwrite confirmation, rename, delete confirmation and "can't save" messages. All are
// asynchronous juce::AlertWindows owned here (one at a time), so they die with their owner (the
// editor) and their callbacks are guarded by a weak reference. Message thread only.
//
// Rules: Save on a loaded user preset overwrites it (that is what Save means); Save on a factory or
// unsaved sound opens Save As. Save As to a name that already belongs to a user preset (compared
// case-insensitively) asks "Overwrite Preset?" first; a factory name, a Windows reserved name or an
// empty name is refused with a message (PresetManager::nameError).
class PresetDialogs
{
public:
    PresetDialogs(PresetManager&, juce::Component& parent, juce::LookAndFeel&);
    ~PresetDialogs();

    void saveCurrent();
    void saveAs();
    void requestSave(const juce::String& name, const juce::String& category); // validates, may ask first
    void rename(int index);
    void confirmDelete(int index);

    bool isShowing() const noexcept { return window_ != nullptr; }
    juce::String dialogTitle() const;
    void close();             // dismisses the open dialog without acting
    void respond(int result); // completes the open dialog as if button `result` was pressed (tests)

    std::function<void()> onPresetsChanged;                                       // a save / rename / delete happened
    std::function<void(const juce::String& title, const juce::String& text)> onMessage; // short LCD feedback

private:
    using Done = std::function<void(int result, juce::AlertWindow&)>;

    void show(std::unique_ptr<juce::AlertWindow>, Done);
    void complete(juce::AlertWindow*, int result);
    void showError(const juce::String& text);
    void save(const juce::String& name, const juce::String& category);
    std::unique_ptr<juce::AlertWindow> makeWindow(const juce::String& title, const juce::String& message) const;

    PresetManager& presets_;
    juce::Component& parent_;
    juce::LookAndFeel& lnf_;
    std::unique_ptr<juce::AlertWindow> window_;
    Done done_;

    JUCE_DECLARE_WEAK_REFERENCEABLE(PresetDialogs)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetDialogs)
};
} // namespace racso
