#include "dsp/fx/StereoDelay.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace racso
{
namespace
{
constexpr float kMinSamples = 4.0f;

float lowpassCoef(double sr, float hz) noexcept
{
    const double fc = std::clamp(static_cast<double>(hz), 5.0, 0.45 * sr);
    return static_cast<float>(1.0 - std::exp(-2.0 * std::numbers::pi * fc / sr));
}
} // namespace

void StereoDelay::prepare(double sampleRate, int maxBlock)
{
    (void)maxBlock; // process() works in place on any block size
    sr_ = sampleRate;
    const int maxSamples = static_cast<int>(std::ceil(static_cast<double>(kMaxSeconds) * sampleRate)) + 8;
    for (auto& l : line_)
        l.allocate(maxSamples);
    fade_.prepare(sampleRate);
    timeCoef_ = fx::onePoleCoef(sampleRate, 0.07);
    smoothCoef_ = fx::onePoleCoef(sampleRate, 0.02);
    duckCoef_ = fx::onePoleCoef(sampleRate, 0.005);
    reset();
}

void StereoDelay::clearState() noexcept
{
    for (auto& l : line_)
        l.clear();
    lp_[0] = lp_[1] = hpLp_[0] = hpLp_[1] = 0.0f;
    snapTime_ = true; // the next start reads at the new time immediately (the line is empty)
    cleared_ = true;
}

void StereoDelay::reset()
{
    clearState();
    init_ = true;
}

void StereoDelay::process(float* L, float* R, int n, const DelayParams& p, float mixOffset, float inputEnvelope)
{
    const float maxSamples = kMaxSeconds * static_cast<float>(sr_);
    const float targetL = std::clamp(p.timeL * static_cast<float>(sr_), kMinSamples, maxSamples);
    const float targetR = std::clamp(p.timeR * static_cast<float>(sr_), kMinSamples, maxSamples);
    const float duckTarget = 1.0f - std::clamp(p.duck, 0.0f, 1.0f) * std::min(1.0f, std::max(inputEnvelope, 0.0f) * 4.0f);
    const float fbTarget = std::clamp(p.feedback, 0.0f, 0.95f);
    const float ppTarget = p.pingpong ? 1.0f : 0.0f;
    const float mixTarget = std::clamp(p.mix + mixOffset, 0.0f, 1.0f);

    if (init_)
    {
        fade_.snap(p.on);
        feedback_.snap(fbTarget);
        pingpong_.snap(ppTarget);
        mix_.snap(mixTarget);
        duckGain_.snap(duckTarget);
        init_ = false;
    }
    if (fade_.fullyOff(p.on))
    {
        if (!cleared_)
            clearState();
        return;
    }
    cleared_ = false;
    if (snapTime_)
    {
        timeSamples_[0].snap(targetL);
        timeSamples_[1].snap(targetR);
        snapTime_ = false;
    }

    const float lpA = lowpassCoef(sr_, p.lowpassHz);
    const float hpA = lowpassCoef(sr_, p.highpassHz);

    for (int i = 0; i < n; ++i)
    {
        const float g = fade_.next(p.on);
        const float mix = mix_.next(mixTarget, smoothCoef_);
        const float fb = feedback_.next(fbTarget, smoothCoef_);
        const float pp = pingpong_.next(ppTarget, smoothCoef_);
        const float duck = duckGain_.next(duckTarget, duckCoef_);
        const float dL = timeSamples_[0].next(targetL, timeCoef_);
        const float dR = timeSamples_[1].next(targetR, timeCoef_);

        // Taps are read before the write: the newest stored sample is one step old, so a read of
        // d - 1 steps back returns the input from exactly d samples ago.
        const float tapL = line_[0].read(dL - 1.0f);
        const float tapR = line_[1].read(dR - 1.0f);

        // Feedback conditioning: low-pass, then high-pass (x - low-pass(x)).
        float fL = tapL, fR = tapR;
        lp_[0] += lpA * (fL - lp_[0]);
        lp_[1] += lpA * (fR - lp_[1]);
        fL = lp_[0];
        fR = lp_[1];
        hpLp_[0] += hpA * (fL - hpLp_[0]);
        hpLp_[1] += hpA * (fR - hpLp_[1]);
        fL -= hpLp_[0];
        fR -= hpLp_[1];
        lp_[0] = fx::flushTiny(lp_[0]);
        lp_[1] = fx::flushTiny(lp_[1]);
        hpLp_[0] = fx::flushTiny(hpLp_[0]);
        hpLp_[1] = fx::flushTiny(hpLp_[1]);

        const float inL = L[i], inR = R[i];
        const float mono = 0.5f * (inL + inR);
        const float wL = inL + pp * (mono - inL) + fb * (fL + pp * (fR - fL));
        const float wR = inR - pp * inR + fb * (fR + pp * (fL - fR));
        line_[0].write(fx::flushTiny(wL));
        line_[1].write(fx::flushTiny(wR));

        const float wetL = tapL * duck, wetR = tapR * duck;
        // Send-style mix: dry stays at unity, the wet signal is added (and faded by the bypass).
        const float send = g * mix;
        L[i] = inL + send * wetL;
        R[i] = inR + send * wetR;
    }
}
} // namespace racso
