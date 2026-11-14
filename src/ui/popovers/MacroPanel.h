#pragma once

#include <array>
#include <memory>

#include "ui/popovers/ModControls.h"
#include "ui/popovers/OverlayCard.h"

namespace racso
{
// Macro assignment editor (overlay card): one column per macro, four assignments each (destination
// combo above a bipolar amount bar), bound to macroM.dstK / macroM.amtK through APVTS attachments.
// The column header shows the macro's current position.
class MacroPanel final : public OverlayCard, private juce::AudioProcessorValueTreeState::Listener, private juce::AsyncUpdater
{
public:
    static constexpr int kMacros = 4, kAssignments = 4;
    static constexpr int kPrefW = 720, kPrefH = 330; // reference (panel) pixels

    explicit MacroPanel(juce::AudioProcessorValueTreeState&);
    ~MacroPanel() override;

    juce::ComboBox& destBox(int macro, int assignment) { return *cell(macro, assignment).dst; }
    AmountSlider& amountSlider(int macro, int assignment) { return cell(macro, assignment).amt->slider(); }

    void paint(juce::Graphics&) override;

private:
    struct Cell
    {
        std::unique_ptr<ParamCombo> dst;
        std::unique_ptr<ParamAmount> amt;
    };

    Cell& cell(int m, int k) { return cells_[static_cast<size_t>(m)][static_cast<size_t>(k)]; }
    void refreshCell(int m, int k);
    juce::Rectangle<int> column(int m) const;
    void layoutContent() override;
    void parameterChanged(const juce::String&, float) override { triggerAsyncUpdate(); } // macro knob moved
    void handleAsyncUpdate() override { repaint(); }

    juce::AudioProcessorValueTreeState& apvts_;
    std::array<std::array<Cell, kAssignments>, kMacros> cells_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MacroPanel)
};
} // namespace racso
