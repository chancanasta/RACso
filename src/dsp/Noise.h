#pragma once

#include <cstdint>

#include "dsp/Choices.h"

namespace racso
{
// White: xorshift32 mapped to [-1, 1). Pink: Paul Kellet's "economy" 3-pole filter on the
// white source, scaled to roughly unit peak. No allocation; safe on the audio thread.
class Noise
{
public:
    void setType(NoiseType t) noexcept { type_ = t; }

    // Restarts the generator from `seed` (0 is replaced by a fixed non-zero seed) and clears the
    // pink filter state. Pass a well-mixed value: xorshift's first outputs track small seeds.
    void seed(uint32_t s) noexcept
    {
        state_ = s != 0 ? s : 0x9E3779B9u;
        b0_ = b1_ = b2_ = 0.f;
    }

    float process() noexcept
    {
        const float white = nextWhite();
        if (type_ != NoiseType::Pink)
            return white;

        b0_ = 0.99765f * b0_ + white * 0.0990460f;
        b1_ = 0.96300f * b1_ + white * 0.2965164f;
        b2_ = 0.57000f * b2_ + white * 1.0526913f;
        return (b0_ + b1_ + b2_ + white * 0.1848f) * kPinkScale;
    }

private:
    // Measured: with 0.25 the peak over 1M samples was 2.24, so 0.11 puts the peak of a long
    // run at about 1.0 (typical RMS is far lower, as for any noise).
    static constexpr float kPinkScale = 0.11f;

    float nextWhite() noexcept
    {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return static_cast<float>(static_cast<int32_t>(state_)) * (1.0f / 2147483648.0f);
    }

    NoiseType type_ = NoiseType::White;
    uint32_t state_ = 0x9E3779B9u; // any non-zero seed
    float b0_ = 0.f, b1_ = 0.f, b2_ = 0.f;
};
} // namespace racso
