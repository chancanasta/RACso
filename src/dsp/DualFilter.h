#pragma once

#include "dsp/Choices.h"
#include "dsp/Svf.h"

namespace racso
{

// Two TPT SVFs with a "separation" control (octaves between the two cutoffs):
//   f1 = cutoff * 2^(-sep/2), f2 = cutoff * 2^(+sep/2)
//   LP24  : lp2(lp1(x))                 HP24 : hp2(hp1(x))
//   BP    : hp(lower) -> lp(higher)     (sep <= 0 swaps so the band stays open)
//   Notch : lp(f1)(x) + hp(f2)(x)       (parallel)
//   LP12  : single SVF at cutoff        (sep ignored)
// Input drive: y = tanh(g x) / tanh(g), g = dB->gain(drive), applied before the filters
// (the tanh(g) divisor keeps peak level roughly constant: auto gain compensation).
// At drive 0 dB the input path is exactly linear (y = x): tanh(x)/tanh(1) alone would add
// ~+2.4 dB and some colour there. Over 0..1 dB the input crossfades from x to the tanh curve,
// so the drive control stays continuous.
//
// Resonance: in the two-stage modes each stage gets stageRes(res) = 0.85 res + 0.15 res^6,
// i.e. 0.85x over most of the range (two resonating stages stay audible but bounded) but
// reaching the full value at res = 1 so the filter can still self-oscillate there.
// The output passes a soft limiter (linear below |1|, asymptote 3) as a hard safety bound.
//
// set() is cheap enough to call per sample: one tan() per active stage (cached when the
// arguments repeat); the drive pow()/tanh() is recomputed only when driveDb changes.
class DualFilter
{
public:
    void prepare(double sampleRate);
    void reset();
    void set(FilterMode mode, float cutoffHz, float res01, float sepOct, float driveDb);
    float process(float x);

private:
    friend struct DualFilterTestAccess; // tests inspect the pre-output-limiter signal

    float processRaw(float x); // everything except the final output limiter

    Svf s1, s2;
    FilterMode mode = FilterMode::LP24;
    double sr = 48000.0;
    float driveGain = 1.0f, driveNorm = 1.0f, driveMix = 0.0f, lastDriveDb = -1.0f;
};

} // namespace racso
