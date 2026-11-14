#pragma once

#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "plugin/Settings.h"
#include "ui/RacsoLookAndFeel.h"
#include "ui/widgets/Knob.h"
#include "ui/widgets/Lcd.h"
#include "ui/widgets/Switch.h"
#include "ui/widgets/Wheel.h"

namespace racso
{

class RacsoProcessor;

// The RACso panel. Everything is laid out once at PanelLayout::refW x refH inside `content_`,
// which is scaled as a whole with an AffineTransform, so text and vector chrome stay crisp at any
// size. The window keeps a 12:7 aspect (900x525 ... 3840x2240); MENU offers preset sizes whose
// choice is remembered in Settings ("uiScale").
class RacsoEditor final : public juce::AudioProcessorEditor
{
public:
    // settingsFileOverride: tests; empty -> the user's settings file.
    explicit RacsoEditor(RacsoProcessor& processor, juce::File settingsFileOverride = {});
    ~RacsoEditor() override;

    void resized() override;

    // Resizes the window to scale x the reference size and stores the scale in Settings.
    void setUiScale(float scale);
    float contentScale() const noexcept { return contentScale_; }

    static constexpr float kMenuScales[] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    static constexpr int kMinW = 900, kMinH = 525, kMaxW = 3840, kMaxH = 2240;

private:
    class Panel;
    class HeaderButton;

    void showMainMenu();
    void addDemoControls();

    RacsoProcessor& proc_;
    Settings settings_;
    RacsoLookAndFeel lnf_;
    juce::ComponentBoundsConstrainer constrainer_;
    std::unique_ptr<Panel> content_;
    float contentScale_ = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RacsoEditor)
};

} // namespace racso
