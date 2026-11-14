#include "dsp/Lfo.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace racso
{
float Lfo::nextRandom() noexcept
{
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<float>(static_cast<int32_t>(rng_)) * (1.0f / 2147483648.0f);
}

void Lfo::reset(uint32_t seed) noexcept
{
    rng_ = seed != 0 ? seed : 0x9E3779B9u;
    phase_ = 0.0;
    fadeElapsed_ = 0.0;
    held_ = nextRandom();
    target_ = nextRandom();
}

void Lfo::noteOn(bool resetPhase) noexcept
{
    fadeElapsed_ = 0.0;
    if (!resetPhase)
        return;
    phase_ = 0.0;
    held_ = nextRandom();
    target_ = nextRandom();
}

float Lfo::process(float hz, LfoWave wave, float fadeSeconds) noexcept
{
    const float p = static_cast<float>(phase_);
    float out = 0.0f;
    switch (wave)
    {
        case LfoWave::Sine:
            out = std::sin(2.0f * std::numbers::pi_v<float> * p);
            break;
        case LfoWave::Triangle:
            out = p < 0.25f ? 4.0f * p : (p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f);
            break;
        case LfoWave::SawUp:
            out = 2.0f * p - 1.0f;
            break;
        case LfoWave::SawDown:
            out = 1.0f - 2.0f * p;
            break;
        case LfoWave::Square:
            out = p < 0.5f ? 1.0f : -1.0f;
            break;
        case LfoWave::SampleHold:
            out = held_;
            break;
        case LfoWave::SmoothRandom:
        default:
            out = held_ + (target_ - held_) * (0.5f - 0.5f * std::cos(std::numbers::pi_v<float> * p));
            break;
    }

    float gain = 1.0f;
    if (fadeSeconds > 0.0f)
    {
        gain = static_cast<float>(std::min(fadeElapsed_ / (static_cast<double>(fadeSeconds) * rate_), 1.0));
        fadeElapsed_ += 1.0;
    }

    phase_ += std::max(static_cast<double>(hz), 0.0) / rate_;
    if (phase_ >= 1.0)
    {
        phase_ -= std::floor(phase_);
        held_ = target_;
        target_ = nextRandom();
    }

    return std::clamp(out * gain, -1.0f, 1.0f);
}
} // namespace racso
