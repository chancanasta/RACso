#pragma once

#include <functional>
#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

#include "plugin/PresetManager.h"
#include "ui/widgets/Lcd.h"

namespace racso
{
// The header: RACso wordmark, the LCD (patch "Pnn NAME" + category, or the last touched control),
// preset step buttons (previous / next -> PresetManager), SAVE and MENU. The LCD follows preset
// changes made elsewhere (program change, state recall) through a 10 Hz poll that repaints only on
// change.
class HeaderBar final : public juce::Component, private juce::Timer
{
public:
    explicit HeaderBar(PresetManager&);
    ~HeaderBar() override;

    Lcd& lcd() noexcept { return lcd_; }
    juce::Button& prevButton() noexcept;
    juce::Button& nextButton() noexcept;
    juce::Button& saveButton() noexcept;
    juce::Button& menuButton() noexcept;

    std::function<void()> onSave, onMenu, onLcdClicked;

    // Re-reads the current preset and updates the LCD if it changed (the timer calls this).
    // force: always rewrite the patch lines and show them at once (after a preset step / save).
    void refreshPatch(bool force = false);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class HeaderButton;
    void timerCallback() override { refreshPatch(); }

    PresetManager& presets_;
    Lcd lcd_;
    std::unique_ptr<HeaderButton> prev_, next_, save_, menu_;
    int shownIndex_ = -2;
    juce::String shownName_, shownCategory_;

    static constexpr float kWordmarkW = 150.0f;
};
} // namespace racso
