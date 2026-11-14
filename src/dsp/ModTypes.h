#pragma once

#include "dsp/Choices.h"

namespace racso
{
// Per-voice modulation offsets, indexed by ModDst. The mod matrix (Task 9) fills them with
// sum(source value * amount), i.e. values around [-1, 1]; the voice scales them per destination
// (at +-1): pitch +-24 st, cutoff +-5 oct, separation +-3 oct, drive +-24 dB, LFO/repeat rate
// x/÷ 8, shape/PW/mix/ring/noise/res/amp/pan +-1.0 of the normalised range, clamped after
// summing. FX destinations are ignored by the voice (they use GlobalModOffsets).
struct VoiceModOffsets
{
    float v[static_cast<int>(ModDst::Count)] = {};
};

struct GlobalModOffsets
{
    float chorusMix = 0.0f, delayMix = 0.0f, reverbMix = 0.0f;
};
} // namespace racso
