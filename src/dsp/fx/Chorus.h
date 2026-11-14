#pragma once

#include "dsp/fx/FxCommon.h"
#include "dsp/fx/FxParams.h"

namespace racso
{
// Stereo modulated-delay chorus.
//
// Each channel has its own delay line fed by that channel's input. Delay times sit between 7 and
// 15 ms (11 ms +- 4 ms * depth) and are swept by sine LFOs read with cubic interpolation.
//   Two:  one modulated delay per channel, the right LFO in opposite phase to the left.
//   Four: two delays per channel, the four LFO phases 90 degrees apart (L: 0 and 90, R: 180 and
//         270); the second tap fades in/out when the mode changes.
// Output = dry * (1 - mix) + wet * mix (chorus keeps the crossfade; delay and reverb are send-style). mix 0 is bit-exact
// dry. Depth, mix and the mode blend are smoothed; the rate only changes the LFO increment, so
// the phase stays continuous.
//
// Toggling .on crossfades over 10 ms. While fully off the effect is skipped and its delay lines
// are cleared once, so re-enabling never replays stale audio.
class Chorus
{
public:
    void prepare(double sampleRate, int maxBlock);
    void reset();
    void process(float* L, float* R, int n, const ChorusParams& p, float mixOffset);

private:
    void clearState() noexcept;

    double sr_ = 48000.0;
    fx::DelayLine line_[2];
    double phase_ = 0.0;
    fx::Smoothed mix_, depth_, four_;
    fx::BypassFade fade_;
    float coef_ = 0.001f;
    bool init_ = true;
    bool cleared_ = true;
};
} // namespace racso
