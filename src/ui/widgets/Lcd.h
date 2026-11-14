#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace racso
{
// Green two-line LCD. Normally shows the patch ("P01  INIT PATCH" + category); showValue()
// shows a control's name and value and reverts to the patch 1.5 s after the last call.
class Lcd : public juce::Component, private juce::Timer
{
public:
    Lcd();

    // index: 0-based preset index (shown 1-based as "P01"); < 0 shows "---".
    void showPatch(const juce::String& name, int index, const juce::String& detail = {});
    void showValue(const juce::String& name, const juce::String& value);
    void revertNow(); // back to the patch display (the timer calls this)
    // A persistent message (e.g. "LEARNING…" while MIDI learn is armed) shown over everything else
    // until clearBanner().
    void setBanner(const juce::String& line1, const juce::String& line2);
    void clearBanner();
    bool isShowingBanner() const noexcept { return banner_; }

    bool isShowingValue() const noexcept { return showingValue_; }
    juce::String line(int row) const; // the text currently displayed on row 0 or 1
    static constexpr int revertDelayMs() { return 1500; }

    // Called on a left click (the editor routes it to the preset browser hook).
    std::function<void()> onClick;

    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void timerCallback() override;

    juce::String patchLine1_, patchLine2_, valueName_, valueText_, bannerLine1_, bannerLine2_;
    bool showingValue_ = false, banner_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Lcd)
};
} // namespace racso
