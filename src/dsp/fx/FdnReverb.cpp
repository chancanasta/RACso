#include "dsp/fx/FdnReverb.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace racso
{
namespace
{
constexpr float kLineMs[FdnReverb::kLines] = { 30.0f, 37.0f, 44.0f, 53.0f, 64.0f, 78.0f, 97.0f, 120.0f };
constexpr float kInjectGain = 0.35355339f; // 1/sqrt(8)
constexpr float kOutGain = 0.35355339f;
constexpr float kInjectSign[FdnReverb::kLines] = { 1, 1, -1, 1, 1, 1, -1, 1 };      // sum != 0: couples into H
constexpr float kOutSignL[FdnReverb::kLines] = { 1, 1, 1, 1, -1, -1, -1, -1 };      // L . R = 0
constexpr float kOutSignR[FdnReverb::kLines] = { 1, -1, 1, -1, 1, -1, 1, -1 };
constexpr float kModHz[2] = { 0.27f, 0.41f };
constexpr int kModLine[2] = { 1, 4 };
constexpr float kModMaxSamples = 8.0f;
constexpr float kScaleMin = 0.25f; // size 0

bool isPrime(int v)
{
    if (v < 2)
        return false;
    for (int d = 2; d * d <= v; ++d)
        if (v % d == 0)
            return false;
    return true;
}

int nextPrime(int v)
{
    while (!isPrime(v))
        ++v;
    return v;
}

float dampCoef(double sr, float damping) noexcept
{
    const double d = std::clamp(static_cast<double>(damping), 0.0, 1.0);
    const double fc = std::min(0.45 * sr, 800.0 + 18000.0 * (1.0 - d) * (1.0 - d));
    return static_cast<float>(1.0 - std::exp(-2.0 * std::numbers::pi * fc / sr));
}
} // namespace

void FdnReverb::prepare(double sampleRate, int maxBlock)
{
    (void)maxBlock; // process() works in place on any block size
    sr_ = sampleRate;
    int last = 0;
    for (int i = 0; i < kLines; ++i)
    {
        // Distinct primes are pairwise coprime; keep them strictly increasing.
        const int target = std::max(static_cast<int>(std::lround(kLineMs[i] * 0.001 * sampleRate)), last + 1);
        const int len = nextPrime(target);
        last = len;
        baseLen_[static_cast<size_t>(i)] = static_cast<float>(len);
        line_[static_cast<size_t>(i)].allocate(len + static_cast<int>(kModMaxSamples) + 4);
    }
    pre_.allocate(static_cast<int>(std::ceil(static_cast<double>(kMaxPredelay) * sampleRate)) + 4);
    fade_.prepare(sampleRate);
    chunkCoef_ = fx::onePoleCoefPerStep(sampleRate, 0.2, kChunk);
    mixCoef_ = fx::onePoleCoef(sampleRate, 0.02);
    preCoef_ = fx::onePoleCoef(sampleRate, 0.05);
    reset();
}

void FdnReverb::clearState() noexcept
{
    for (auto& l : line_)
        l.clear();
    pre_.clear();
    damp_.fill(0.0f);
    cleared_ = true;
}

void FdnReverb::reset()
{
    clearState();
    modPhase_[0] = 0.0;
    modPhase_[1] = 0.25;
    init_ = true;
}

void FdnReverb::process(float* L, float* R, int n, const ReverbParams& p, float mixOffset)
{
    const float scaleTarget = kScaleMin + (1.0f - kScaleMin) * std::clamp(p.size, 0.0f, 1.0f);
    const float decayTarget = std::clamp(p.decay, 0.05f, 30.0f);
    const float dampTarget = std::clamp(p.damping, 0.0f, 1.0f);
    const float preTarget = std::clamp(p.predelay, 0.0f, kMaxPredelay) * static_cast<float>(sr_);
    const float mixTarget = std::clamp(p.mix + mixOffset, 0.0f, 1.0f);

    if (init_)
    {
        fade_.snap(p.on);
        scale_.snap(scaleTarget);
        decay_.snap(decayTarget);
        damping_.snap(dampTarget);
        predelay_.snap(preTarget);
        mix_.snap(mixTarget);
        init_ = false;
    }
    if (fade_.fullyOff(p.on))
    {
        if (!cleared_)
            clearState();
        scale_.snap(scaleTarget); // start the next run at the current settings
        decay_.snap(decayTarget);
        damping_.snap(dampTarget);
        predelay_.snap(preTarget);
        return;
    }
    cleared_ = false;

    const float modDepth = kModMaxSamples * std::clamp(p.mod, 0.0f, 1.0f);
    const double modInc[2] = { kModHz[0] / sr_, kModHz[1] / sr_ };
    const float srF = static_cast<float>(sr_);

    for (int pos = 0; pos < n; pos += kChunk)
    {
        const int m = std::min(kChunk, n - pos);

        // Per-chunk control update: the scale ramps linearly across the chunk (per-sample
        // interpolation, so read positions never jump); decay / damping change per chunk.
        const float scaleStart = static_cast<float>(scale_.cur);
        const float scaleEnd = scale_.next(scaleTarget, chunkCoef_);
        const float scaleStep = (scaleEnd - scaleStart) / static_cast<float>(m);
        const float decay = decay_.next(decayTarget, chunkCoef_);
        const float damping = damping_.next(dampTarget, chunkCoef_);
        const float dampA = dampCoef(sr_, damping);
        for (size_t i = 0; i < static_cast<size_t>(kLines); ++i)
            gain_[i] = std::pow(10.0f, -3.0f * baseLen_[i] * scaleEnd / (decay * srF));

        float scale = scaleStart;
        for (int k = 0; k < m; ++k)
        {
            const int idx = pos + k;
            scale += scaleStep;
            const float g = fade_.next(p.on);
            const float mix = mix_.next(mixTarget, mixCoef_);
            const float preSamples = predelay_.next(preTarget, preCoef_);

            // Pre-delay on the mono sum (written first, so a delay of 0 passes straight through).
            const float inL = L[idx], inR = R[idx];
            pre_.write(0.5f * (inL + inR));
            const float in = pre_.readLinear(preSamples);

            float modOff[kLines] = {};
            for (int j = 0; j < 2; ++j)
            {
                modOff[kModLine[j]] = modDepth * std::sin(2.0f * std::numbers::pi_v<float> * static_cast<float>(modPhase_[j]));
                modPhase_[j] += modInc[j];
                modPhase_[j] -= std::floor(modPhase_[j]);
            }

            float v[kLines];
            float sum = 0.0f;
            float wetL = 0.0f, wetR = 0.0f;
            for (size_t i = 0; i < static_cast<size_t>(kLines); ++i)
            {
                // Read before the write: d - 1 steps back is the sample from d writes ago.
                const float x = line_[i].read(baseLen_[i] * scale + modOff[i] - 1.0f);
                damp_[i] += dampA * (gain_[i] * x - damp_[i]);
                damp_[i] = fx::flushTiny(damp_[i]);
                v[i] = damp_[i];
                sum += v[i];
                wetL += kOutSignL[i] * v[i];
                wetR += kOutSignR[i] * v[i];
            }
            const float mixed = 0.25f * sum; // (2/8) * sum
            const float inj = kInjectGain * in;
            for (size_t i = 0; i < static_cast<size_t>(kLines); ++i)
                line_[i].write(fx::flushTiny(v[i] - mixed + kInjectSign[i] * inj));

            wetL *= kOutGain;
            wetR *= kOutGain;
            // Send-style mix: dry stays at unity, the wet signal is added (and faded by the bypass).
            const float send = g * mix;
            L[idx] = inL + send * wetL;
            R[idx] = inR + send * wetR;
        }
    }
}
} // namespace racso
