#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "ui/widgets/Knob.h"
#include "ui/widgets/Stepper.h"
#include "ui/widgets/Switch.h"

namespace racso
{
// What a section needs from the editor to build bound controls.
struct UiContext
{
    juce::AudioProcessorValueTreeState& apvts;
    // Records the control bound to a parameter (editor's controlsById: MIDI learn, tests).
    std::function<void(const juce::String& paramId, juce::Component&)> registerControl;
    // A control was touched: show its name and value on the LCD.
    std::function<void(const juce::String& name, const juce::String& value)> touch;
};

// A framed panel section: draws the frame with its title and accent strip, reports clicks on the
// title row (onTitleClicked), optionally shows small tab buttons in the title row, and builds
// bound controls (Knob / Switch / Stepper) that are registered with the editor.
//
// Every section keeps its controls below the frame's label row (kTitleH); content() is the area
// left for them.
class SectionBase : public juce::Component
{
public:
    static constexpr int kTitleH = 24; // accent strip + label + rule
    static constexpr int kPad = 8;     // inner padding left / right / bottom

    // Standard control cells (reference pixels).
    static constexpr int kKnobW = 46, kKnobH = 54; // knob body 38 + label
    static constexpr int kToggleH = 16;            // compact on/off switch row

    SectionBase(juce::String title, juce::Colour accent);
    ~SectionBase() override;

    juce::Colour accent() const noexcept { return accent_; }
    const juce::String& title() const noexcept { return title_; }

    std::function<void()> onTitleClicked;

    // Tabs in the title row (right-aligned). Each tab owns a page component: the controls built
    // while a page is the target are children of that page; only the current page is visible.
    void setTabs(const juce::StringArray& names);
    int numTabs() const noexcept { return static_cast<int>(pages_.size()); }
    int currentTab() const noexcept { return currentTab_; }
    void setCurrentTab(int index);
    juce::Component& page(int index) { return *pages_[static_cast<size_t>(index)]; }

    juce::Rectangle<int> content() const; // local area below the title row, padded

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent&) override;

protected:
    // Builders: create, bind, register, route touches to the LCD and add to the current target.
    Knob& addKnob(UiContext&, const juce::String& paramId, const juce::String& label);
    Switch& addSwitch(UiContext&, const juce::String& paramId, const juce::String& label);
    Stepper& addStepper(UiContext&, const juce::String& paramId, const juce::String& caption);

    // Controls built after this call go into `target` (a tab page, or this section by default).
    void setTarget(juce::Component* target) { target_ = target != nullptr ? target : this; }
    juce::Component& target() { return *target_; }

    // Calls fn(on) now and whenever the bool parameter changes (message thread), e.g. to swap a
    // free-running rate knob for a tempo-division stepper.
    void followBool(UiContext&, const juce::String& paramId, std::function<void(bool)> fn);

    // Adopts a component (kept alive by the section) and adds it to the current target.
    template <typename T>
    T& own(std::unique_ptr<T> c)
    {
        auto& ref = *c;
        target_->addAndMakeVisible(ref);
        owned_.push_back(std::move(c));
        return ref;
    }

    // Laid out by subclasses; called from resized() after the pages have been sized.
    virtual void layoutContent() {}
    // Where the hairline after the title ends (< 0: frame default; 0: no rule).
    virtual float titleRuleRight() const;

    // A small dim caption, drawn by subclasses in paintOverChildren or paint (e.g. sub-group names).
    static void drawSubLabel(juce::Graphics&, juce::Rectangle<int> area, const juce::String& text, juce::Colour colour);

private:
    class TabButton;

    juce::String title_;
    juce::Colour accent_;
    juce::Component* target_ = this;
    std::vector<std::unique_ptr<juce::Component>> owned_;
    std::vector<std::unique_ptr<juce::Component>> pages_;
    std::vector<std::unique_ptr<TabButton>> tabButtons_;
    std::vector<std::unique_ptr<juce::ParameterAttachment>> followers_;
    int currentTab_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SectionBase)
};
} // namespace racso
