#pragma once

#include <functional>

#include <juce_gui_basics/juce_gui_basics.h>

namespace racso
{
// Base for the overlay cards the editor shows over its scrim (mod matrix, macros, preset browser):
// a section-style frame with the title in the accent colour, a CLOSE button in the title row and
// Escape to close. close() calls onClose; the owner removes the overlay there, which may delete
// this card synchronously (JUCE's button / key dispatch checks for deletion afterwards).
class OverlayCard : public juce::Component
{
public:
    static constexpr int kPad = 14;    // inner padding
    static constexpr int kTitleH = 30; // frame title row

    OverlayCard(juce::String title, juce::Colour accent);
    ~OverlayCard() override;

    std::function<void()> onClose;
    void close();
    juce::Button& closeButton() noexcept { return closeButton_; }

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

    juce::Colour accent() const noexcept { return accent_; }
    static void styleButton(juce::TextButton&, juce::Colour accent, bool accentText = false);

protected:
    juce::Rectangle<int> content() const; // below the title row, padded
    virtual void layoutContent() {}

private:
    juce::String title_;
    juce::Colour accent_;
    juce::TextButton closeButton_ { "CLOSE" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OverlayCard)
};
} // namespace racso
