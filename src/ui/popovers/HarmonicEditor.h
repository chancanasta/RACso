#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>

#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/WaveBank.h"

namespace racso
{
class RacsoProcessor;

// Additive editor for the eight custom waves, shown as an overlay card inside the editor's panel
// (not a separate window, so it works in hosts that dislike extra top-level windows). 32 vertical
// bars set the amplitudes of harmonics 1..32 (press and drag to draw; values between two mouse
// events are interpolated across the bars passed over), with a live one-cycle preview of the slot,
// a slot selector 1-8, preset shapes, Copy / Paste / Clear and Close (also Escape).
//
// Every change goes to RacsoProcessor::setCustomHarmonics, which rebuilds the tables in the
// background and makes them live at once (notes keep playing). The editor opens on the custom slot
// the oscillator uses (slot 1 for a basic wave) and never changes the oscillator's wave selection.
// A 10 Hz timer picks up recipe changes made elsewhere (e.g. a patch load) while no drag is active.
class HarmonicEditor final : public juce::Component, private juce::Timer
{
public:
    using Row = std::array<float, kCustomHarmonics>;
    enum class Preset { Saw, Square, Organ, Bell, Hollow, Sine, Count };

    static constexpr int kPrefW = 600, kPrefH = 324; // reference (panel) pixels
    static constexpr int kPreviewPoints = 256;

    HarmonicEditor(RacsoProcessor&, int oscIndex); // oscIndex 1 or 2
    ~HarmonicEditor() override;

    int oscIndex() const noexcept { return osc_; }
    int slot() const noexcept { return slot_; } // 0..7
    void setSlot(int slot);

    const Row& bars() const noexcept { return bars_; }
    const std::array<float, kPreviewPoints>& preview() const noexcept { return preview_; }
    // Local column of bar i (the full drawable height: top = 1.0, bottom = 0.0).
    juce::Rectangle<int> barBounds(int index) const;

    void applyPreset(Preset);
    void copy();
    void paste(); // no-op until something was copied
    void clear();
    void close(); // calls onClose (the owner removes the overlay; it may delete this synchronously)

    std::function<void()> onClose;

    static Row presetRecipe(Preset); // peak-normalised, original recipes
    static juce::String presetName(Preset);

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void setBars(const Row& bars, bool send);
    void drawTo(juce::Point<float> p);
    int barAt(float x) const;
    float valueAt(float y) const;
    void rebuildPreview();
    void updateSlotButtons();
    void paintBars(juce::Graphics&) const;
    void paintPreview(juce::Graphics&) const;

    RacsoProcessor& proc_;
    const int osc_;
    int slot_ = 0;
    Row bars_ {};
    std::array<float, kPreviewPoints> preview_ {};
    juce::Path previewPath_;

    bool drawing_ = false;
    int lastBar_ = -1;
    float lastValue_ = 0.0f;
    int hoverBar_ = -1;

    juce::Rectangle<int> barsArea_, previewArea_;
    std::array<std::unique_ptr<juce::TextButton>, kNumCustomWaves> slotButtons_;
    std::array<std::unique_ptr<juce::TextButton>, static_cast<size_t>(Preset::Count)> presetButtons_;
    juce::TextButton copyButton_ { "COPY" }, pasteButton_ { "PASTE" }, clearButton_ { "CLEAR" }, closeButton_ { "CLOSE" };

    static inline std::optional<Row> clipboard_; // shared by every editor in the process (message thread)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HarmonicEditor)
};
} // namespace racso
