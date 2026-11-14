#include "dsp/DualFilter.h"

#include <algorithm>
#include <cmath>

namespace racso
{

namespace
{
constexpr float kOutputKnee = 1.0f;
constexpr float kOutputRange = 2.0f; // softLimit asymptote = 1 + 2 = 3
constexpr float kMaxDriveDb = 24.0f;
constexpr float kDriveFadeDb = 1.0f; // linear -> tanh crossfade range (0 dB is exactly linear)
} // namespace

void DualFilter::prepare(double sampleRate)
{
    sr = sampleRate;
    lastDriveDb = -1.0f;
    reset();
}

void DualFilter::reset()
{
    s1.reset();
    s2.reset();
}

void DualFilter::set(FilterMode m, float cutoffHz, float res01, float sepOct, float driveDb)
{
    mode = m;

    if (driveDb != lastDriveDb)
    {
        lastDriveDb = driveDb;
        const float db = std::clamp(driveDb, 0.0f, kMaxDriveDb);
        driveGain = std::pow(10.0f, db / 20.0f);
        driveNorm = 1.0f / std::tanh(driveGain);
        driveMix = std::min(db / kDriveFadeDb, 1.0f);
    }

    const float res = std::clamp(res01, 0.0f, 1.0f);

    if (mode == FilterMode::LP12)
    {
        s1.set(cutoffHz, res, sr);
        return;
    }

    const float sep = std::clamp(sepOct, -3.0f, 3.0f);
    const float half = 0.5f * sep;
    float f1 = cutoffHz * std::exp2(-half);
    float f2 = cutoffHz * std::exp2(half);

    // Two resonating stages: 0.85x over most of the range, full resonance only at the very top.
    const float r2 = res * res * res * res * res * res;
    const float stageRes = 0.85f * res + 0.15f * r2;

    if (mode == FilterMode::BP && f1 > f2)
        std::swap(f1, f2); // HP at the lower frequency, LP at the higher: keep the band open

    s1.set(f1, stageRes, sr);
    s2.set(f2, stageRes, sr);
}

float DualFilter::process(float x)
{
    return softLimit(processRaw(x), kOutputKnee, kOutputRange);
}

float DualFilter::processRaw(float x)
{
    float in = x;
    if (driveMix > 0.0f)
        in += (std::tanh(driveGain * x) * driveNorm - x) * driveMix;
    float y = 0.0f;
    switch (mode)
    {
        case FilterMode::LP24:
            y = s2.process(s1.process(in).lp).lp;
            break;
        case FilterMode::HP24:
            y = s2.process(s1.process(in).hp).hp;
            break;
        case FilterMode::BP:
            y = s2.process(s1.process(in).hp).lp;
            break;
        case FilterMode::Notch:
            y = s1.process(in).lp + s2.process(in).hp;
            break;
        case FilterMode::LP12:
        default:
            y = s1.process(in).lp;
            break;
    }
    return y;
}

} // namespace racso
