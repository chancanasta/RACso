#pragma once

#include <cstdint>

#include "dsp/Choices.h"

namespace racso
{
// Bipolar LFO (-1..1), evaluated once per call at the rate given to prepare().
//
// noteOn(resetPhase) always restarts the fade-in; the phase is also reset (and fresh random
// values drawn) only when resetPhase is true. The voice passes its `lfoN.retrig` setting.
// SampleHold draws a new random value each cycle; SmoothRandom cosine-interpolates between
// successive random values, one per cycle. The generator is a seeded xorshift32.
class Lfo
{
public:
    void prepare(double rate) noexcept { rate_ = rate; }
    void reset(uint32_t seed) noexcept;
    void noteOn(bool resetPhase = true) noexcept;
    float process(float hz, LfoWave wave, float fadeSeconds) noexcept;

private:
    float nextRandom() noexcept; // [-1, 1)

    double rate_ = 48000.0;
    double phase_ = 0.0;
    double fadeElapsed_ = 0.0; // samples since the fade restarted
    uint32_t rng_ = 0x9E3779B9u;
    float held_ = 0.0f;   // S&H value / smooth-random segment start
    float target_ = 0.0f; // smooth-random segment end
};
} // namespace racso
