#pragma once

#include "dsp/WaveBank.h"
#include "ui/sections/SectionBase.h"
#include "ui/widgets/WaveDisplay.h"

namespace racso
{
// OSC 1 / OSC 2: waveform scope (click -> onWaveDisplayClicked), wave selector, shape and pulse
// width; OSC 2 adds octave, semitone, fine and sync.
class OscSection final : public SectionBase
{
public:
    OscSection(UiContext&, WaveBank&, int oscIndex); // oscIndex 1 or 2

    WaveDisplay& waveDisplay() noexcept { return *display_; }
    std::function<void()> onWaveDisplayClicked;

private:
    void layoutContent() override;

    int osc_;
    WaveDisplay* display_ = nullptr;
    Stepper* wave_ = nullptr;
    Knob *shape_ = nullptr, *pw_ = nullptr, *fine_ = nullptr;
    Stepper *octave_ = nullptr, *semi_ = nullptr;
    Switch* sync_ = nullptr;
};
} // namespace racso
