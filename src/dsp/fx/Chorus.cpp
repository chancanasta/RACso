#include "dsp/fx/Chorus.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace racso
{
namespace
{
constexpr float kCentreMs = 11.0f;
constexpr float kSweepMs = 4.0f; // +- at depth 1: 7 .. 15 ms
constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;

inline float lfo(double phase, double offset) noexcept
{
    double p = phase + offset;
    p -= std::floor(p);
    return std::sin(kTwoPi * static_cast<float>(p));
}
} // namespace

void Chorus::prepare(double sampleRate, int maxBlock)
{
    (void)maxBlock; // process() works in place on any block size
    sr_ = sampleRate;
    const int maxSamples = static_cast<int>(std::ceil(0.020 * sampleRate)) + 8;
    for (auto& l : line_)
        l.allocate(maxSamples);
    fade_.prepare(sampleRate);
    coef_ = fx::onePoleCoef(sampleRate, 0.02);
    reset();
}

void Chorus::clearState() noexcept
{
    for (auto& l : line_)
        l.clear();
    cleared_ = true;
}

void Chorus::reset()
{
    clearState();
    phase_ = 0.0;
    init_ = true;
}

void Chorus::process(float* L, float* R, int n, const ChorusParams& p, float mixOffset)
{
    if (init_)
    {
        fade_.snap(p.on);
        mix_.snap(std::clamp(p.mix + mixOffset, 0.0f, 1.0f));
        depth_.snap(p.depth);
        four_.snap(p.mode == ChorusMode::Four ? 1.0f : 0.0f);
        init_ = false;
    }
    if (fade_.fullyOff(p.on))
    {
        if (!cleared_)
            clearState();
        return;
    }
    cleared_ = false;

    const float mixTarget = std::clamp(p.mix + mixOffset, 0.0f, 1.0f);
    const float depthTarget = std::clamp(p.depth, 0.0f, 1.0f);
    const float fourTarget = p.mode == ChorusMode::Four ? 1.0f : 0.0f;
    const double inc = std::clamp(static_cast<double>(p.rateHz), 0.01, 20.0) / sr_;
    const float sweepSamples = kSweepMs * 0.001f * static_cast<float>(sr_);
    const float centreSamples = kCentreMs * 0.001f * static_cast<float>(sr_);

    for (int i = 0; i < n; ++i)
    {
        const float g = fade_.next(p.on);
        const float mix = mix_.next(mixTarget, coef_);
        const float depth = depth_.next(depthTarget, coef_);
        const float four = four_.next(fourTarget, coef_);

        line_[0].write(L[i]);
        line_[1].write(R[i]);

        const float amp = sweepSamples * depth;
        // Phases (cycles): L 0, R 0.5 (opposite); second taps 0.25 / 0.75 (Four).
        const float wetL = line_[0].read(centreSamples + amp * lfo(phase_, 0.0));
        const float wetR = line_[1].read(centreSamples + amp * lfo(phase_, 0.5));
        // four = 1: 0.5 * (tap1 + tap2) per channel; four = 0: tap1 only.
        float outWetL = wetL, outWetR = wetR;
        if (four > 0.0f)
        {
            const float wetL2 = line_[0].read(centreSamples + amp * lfo(phase_, 0.25));
            const float wetR2 = line_[1].read(centreSamples + amp * lfo(phase_, 0.75));
            outWetL = wetL + 0.5f * four * (wetL2 - wetL);
            outWetR = wetR + 0.5f * four * (wetR2 - wetR);
        }

        phase_ += inc;
        phase_ -= std::floor(phase_);

        const float dryL = L[i], dryR = R[i];
        const float procL = dryL + mix * (outWetL - dryL);
        const float procR = dryR + mix * (outWetR - dryR);
        L[i] = dryL + g * (procL - dryL);
        R[i] = dryR + g * (procR - dryR);
    }
}
} // namespace racso
