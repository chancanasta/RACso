#include "dsp/Oscillator.h"

#include <algorithm>
#include <cmath>

#include "dsp/FloatChecks.h"

namespace racso
{
void Oscillator::reset(double phase01) noexcept
{
    phase_ = phase01 - std::floor(phase01);
    oldPhase_ = phase_;
    fadeLeft_ = 0;
    wrapped_ = false;
    fracSinceWrap_ = 0.0;
}

void Oscillator::setWave(Waveform w, const WaveBank& bank) noexcept
{
    bank_ = &bank;
    wave_ = w;
    refreshTables();
}

void Oscillator::refreshTables() noexcept
{
    if (bank_ == nullptr)
        return;

    const CustomWaveSet* custom = bank_->custom(); // read once; used for both tables
    const int customIndex = static_cast<int>(wave_) - static_cast<int>(Waveform::Custom1);

    const WaveTable* basic = &bank_->saw();
    switch (wave_)
    {
        case Waveform::Triangle: basic = &bank_->triangle(); break;
        case Waveform::Sine: basic = &bank_->sine(); break;
        default: break; // Saw and Pulse (Pulse is built from two saw reads)
    }

    if (custom == nullptr) // not expected since the bank publishes defaults, but stay safe
    {
        table_ = nextTable_ = basic;
        return;
    }

    if (customIndex >= 0)
    {
        table_ = &custom->tables[static_cast<size_t>(customIndex)];
        nextTable_ = &custom->tables[static_cast<size_t>((customIndex + 1) % kNumCustomWaves)];
    }
    else
    {
        table_ = basic;
        nextTable_ = &custom->tables[0];
    }
}

void Oscillator::setShape(float morph01) noexcept
{
    shape_ = std::clamp(morph01, 0.f, 1.f);
}

void Oscillator::setPulseWidth(float pw) noexcept
{
    pw_ = std::clamp(pw, 0.01f, 0.99f);
}

float Oscillator::readWave(double phase, const MipBlend& blend) const noexcept
{
    if (wave_ != Waveform::Pulse)
        return table_->read(phase, blend);

    // Difference of two band-limited saws pw of a cycle apart. Each saw has no DC, so
    // the difference is DC free by construction (no correction term needed). With a falling
    // saw, saw(t + pw) - saw(t) is +2(1 - pw) for a fraction pw of the cycle and -2pw for the
    // rest; the gain scales the larger excursion to unit level.
    double shifted = phase + static_cast<double>(pw_);
    if (shifted >= 1.0)
        shifted -= 1.0;
    const float gain = 0.5f / std::max(pw_, 1.0f - pw_);
    return gain * (table_->read(shifted, blend) - table_->read(phase, blend));
}

float Oscillator::readBoth(double phase, const MipBlend& blend) const noexcept
{
    const float a = readWave(phase, blend);
    if (shape_ <= 0.f)
        return a;
    const float b = nextTable_->read(phase, blend);
    return shape_ >= 1.f ? b : a + (b - a) * shape_;
}

float Oscillator::process(double phaseInc) noexcept
{
    if (table_ == nullptr) // setWave() was never called
        return 0.f;

    // A NaN / Inf increment (bad pitch input) would poison the phase for good: treat it as 0.
    // (isFiniteBits survives /fp:fast, where std::isfinite may be folded away.)
    if (!isFiniteBits(phaseInc))
        phaseInc = 0.0;
    phaseInc = std::max(phaseInc, 0.0);
    if (phaseInc != cachedInc_)
    {
        cachedInc_ = phaseInc;
        cachedBlend_ = WaveTable::selectMip(phaseInc);
    }

    float out = readBoth(phase_, cachedBlend_);
    if (fadeLeft_ > 0)
    {
        // Weight of the old trajectory runs 4/5, 3/5, 2/5, 1/5 over the four fade samples.
        const float old = readBoth(oldPhase_, cachedBlend_);
        const float w = static_cast<float>(fadeLeft_) / static_cast<float>(kSyncFade + 1);
        out += (old - out) * w;
        oldPhase_ += phaseInc;
        oldPhase_ -= std::floor(oldPhase_);
        --fadeLeft_;
    }

    phase_ += phaseInc;
    wrapped_ = phase_ >= 1.0;
    if (wrapped_)
    {
        phase_ -= std::floor(phase_);
        fracSinceWrap_ = phaseInc > 0.0 ? phase_ / phaseInc : 0.0;
    }
    return out;
}

void Oscillator::hardSync(double fracSinceWrap, double phaseInc) noexcept
{
    oldPhase_ = phase_;
    fadeLeft_ = kSyncFade;
    phase_ = std::clamp(fracSinceWrap, 0.0, 1.0) * std::max(phaseInc, 0.0);
    phase_ -= std::floor(phase_);
}
} // namespace racso
