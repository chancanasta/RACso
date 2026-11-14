#pragma once

#include <array>
#include <memory>

#include "ui/popovers/ModControls.h"
#include "ui/popovers/OverlayCard.h"

namespace racso
{
// Mod matrix editor (overlay card): 8 rows of source combo, destination combo and bipolar amount,
// bound to modS.src / modS.dst / modS.amt through APVTS attachments, so edits reach the host as
// automation and host changes show up at once. A row whose source or destination is None is drawn
// dimmed. FX destinations (Chorus / Delay / Reverb Mix) carry kFxTooltip: they are applied once per
// block after the voices are summed, so only global sources reach them.
class ModMatrixPanel final : public OverlayCard
{
public:
    static constexpr int kSlots = 8;
    static constexpr int kPrefW = 640, kPrefH = 392; // reference (panel) pixels
    static constexpr const char* kFxTooltip =
        "Responds to global sources only (mono LFOs, wheel, aftertouch, expression, bend, macros)";

    explicit ModMatrixPanel(juce::AudioProcessorValueTreeState&);
    ~ModMatrixPanel() override;

    juce::ComboBox& sourceBox(int slot) { return *rows_[static_cast<size_t>(slot)].src; }
    juce::ComboBox& destBox(int slot) { return *rows_[static_cast<size_t>(slot)].dst; }
    AmountSlider& amountSlider(int slot) { return rows_[static_cast<size_t>(slot)].amt->slider(); }

    static bool isFxDestination(int dst);

    void paint(juce::Graphics&) override;

private:
    struct Row
    {
        std::unique_ptr<ParamCombo> src, dst;
        std::unique_ptr<ParamAmount> amt;
    };

    void layoutContent() override;
    void refreshRow(int slot);
    juce::Rectangle<int> rowBounds(int slot) const;

    std::array<Row, kSlots> rows_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModMatrixPanel)
};
} // namespace racso
