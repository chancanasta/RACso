#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp/Choices.h"

namespace racso
{
struct EnvParams
{
    float delay = 0.0f;   // seconds; applies at noteOn from idle only (not on repeats / retriggers)
    float attack = 0.01f; // seconds
    float decay = 0.2f;   // seconds
    float sustain = 0.7f; // 0..1
    float release = 0.2f; // seconds
    bool repeat = false;
    float repeatHz = 1.0f;
    float velAttackScale = 1.0f;  // multiplies the attack time
    float velReleaseScale = 1.0f; // multiplies the release time
};

// One-pole coefficient so that a first-order segment has time constant tau = seconds / 4.6
// (the segment is ~99% complete after `seconds`). Times are floored so a zero time is an
// (almost) instant step rather than a division by zero.
inline float envCoef(float seconds, double rate) noexcept
{
    const double tau = std::max(static_cast<double>(seconds), 1.0e-4) / 4.6;
    return static_cast<float>(1.0 - std::exp(-1.0 / (tau * rate)));
}

// Attack aims at 1.2 and stops at 1, so reaching 1 from 0 takes ln(6) time constants.
inline float envAttackCoef(float seconds, double rate) noexcept
{
    const double tau = std::max(static_cast<double>(seconds), 1.0e-4) / std::log(6.0);
    return static_cast<float>(1.0 - std::exp(-1.0 / (tau * rate)));
}

// DADSR envelope with exponential segments, run per sample at the voice's internal rate.
//
// Segments are one-pole filters aimed slightly past their goal so they reach it in finite
// time without a visible kink: attack aims at 1.2 and is clamped at 1 (a from-zero attack
// reaches 1 in exactly the stated time), decay aims 0.01 below the sustain level and
// switches to Sustain when it crosses it, release aims at -0.01 and goes Idle at 0. A full
// range release/decay therefore takes the stated time. Retriggering (noteOn while active)
// restarts Attack from the current level and skips the Delay stage, so the level never jumps.
//
// Repeat: with `repeat` set, Attack restarts from the current level every 1/repeatHz seconds
// since the last (re)trigger. If Decay finishes sooner the envelope waits at Sustain until the
// period elapses; if the period is shorter than Attack+Decay the restart cuts the decay short.
// Release always ends it.
class Envelope
{
public:
    enum Stage { Idle, Delay, Attack, Decay, Sustain, Release };

    void prepare(double rate) noexcept
    {
        rate_ = rate;
        sustainCoef_ = envCoef(0.005f, rate);
        level_ = 0.0f;
        stage_ = Idle;
        fast_ = false;
        attackT_ = decayT_ = releaseT_ = repeatHz_ = -1.0f; // force coefficient recompute
    }

    void noteOn() noexcept
    {
        fast_ = false;
        sinceTrigger_ = 0;
        stage_ = level_ > 1.0e-4f ? Attack : Delay;
        if (stage_ == Delay)
            level_ = 0.0f;
    }

    void noteOff() noexcept
    {
        if (stage_ == Idle || stage_ == Release)
            return;
        if (stage_ == Delay)
        {
            stage_ = Idle;
            level_ = 0.0f;
            return;
        }
        stage_ = Release;
    }

    // Voice-steal fade: linear ramp from the current level to 0, idle within `seconds`.
    void fastRelease(float seconds) noexcept
    {
        if (stage_ == Idle)
            return;
        if (level_ <= 0.0f)
        {
            stage_ = Idle;
            level_ = 0.0f;
            return;
        }
        fast_ = true;
        stage_ = Release;
        const double n = std::max(static_cast<double>(seconds) * rate_, 1.0);
        fastStep_ = static_cast<float>(level_ / n);
    }

    float process(const EnvParams& p) noexcept
    {
        if (stage_ == Idle)
            return 0.0f;

        updateCoefs(p);
        ++sinceTrigger_;

        if (stage_ == Delay)
        {
            if (static_cast<double>(sinceTrigger_) < static_cast<double>(p.delay) * rate_)
                return 0.0f;
            stage_ = Attack;
            sinceTrigger_ = 0;
        }

        if (p.repeat && stage_ != Release && sinceTrigger_ >= periodSamples_)
        {
            stage_ = Attack;
            sinceTrigger_ = 0;
        }

        const float sustain = std::clamp(p.sustain, 0.0f, 1.0f);

        switch (stage_)
        {
            case Attack:
                level_ += (1.2f - level_) * attackCoef_;
                if (level_ >= 1.0f)
                {
                    level_ = 1.0f;
                    stage_ = Decay;
                }
                break;

            case Decay:
                level_ += (sustain - 0.01f - level_) * decayCoef_;
                if (level_ <= sustain)
                {
                    level_ = sustain;
                    stage_ = Sustain;
                }
                break;

            case Sustain:
                level_ += (sustain - level_) * sustainCoef_; // glide when sustain is moved
                break;

            case Release:
                if (fast_)
                    level_ -= fastStep_;
                else
                    level_ += (-0.01f - level_) * releaseCoef_;
                if (level_ <= 0.0f)
                {
                    level_ = 0.0f;
                    stage_ = Idle;
                    fast_ = false;
                }
                break;

            case Idle:
            case Delay:
                break;
        }
        return level_;
    }

    bool active() const noexcept { return stage_ != Idle; }
    Stage stage() const noexcept { return stage_; }
    float level() const noexcept { return level_; }

private:
    // Times can change every sub-block; recompute coefficients only when a value changes.
    void updateCoefs(const EnvParams& p) noexcept
    {
        const float a = p.attack * p.velAttackScale;
        const float r = p.release * p.velReleaseScale;
        if (a != attackT_)
        {
            attackT_ = a;
            attackCoef_ = envAttackCoef(a, rate_);
        }
        if (p.decay != decayT_)
        {
            decayT_ = p.decay;
            decayCoef_ = envCoef(p.decay, rate_);
        }
        if (r != releaseT_)
        {
            releaseT_ = r;
            releaseCoef_ = envCoef(r, rate_);
        }
        if (p.repeatHz != repeatHz_)
        {
            repeatHz_ = p.repeatHz;
            periodSamples_ = static_cast<int64_t>(rate_ / std::max(static_cast<double>(p.repeatHz), 0.01));
        }
    }

    double rate_ = 48000.0;
    Stage stage_ = Idle;
    float level_ = 0.0f;
    bool fast_ = false;
    float fastStep_ = 0.0f;
    int64_t sinceTrigger_ = 0;
    int64_t periodSamples_ = 48000;
    float sustainCoef_ = 0.01f;
    float attackCoef_ = 0.0f, decayCoef_ = 0.0f, releaseCoef_ = 0.0f;
    float attackT_ = -1.0f, decayT_ = -1.0f, releaseT_ = -1.0f, repeatHz_ = -1.0f;
};

// Simple modulation envelope. AD: attack then decay, gate ignored. AR: attack, hold at 1 until
// noteOff, then decay (the decay time is the release). Same exponential shape as Envelope.
class ModEnvelope
{
public:
    enum Stage { Idle, Attack, Hold, Decay };

    void prepare(double rate) noexcept
    {
        rate_ = rate;
        level_ = 0.0f;
        stage_ = Idle;
        attackT_ = decayT_ = -1.0f;
    }

    void noteOn() noexcept { stage_ = Attack; } // restarts from the current level

    void noteOff() noexcept
    {
        if (stage_ == Hold || (stage_ == Attack && arMode_))
            stage_ = Decay;
    }

    float process(float attack, float decay, ModEnvMode mode) noexcept
    {
        if (stage_ == Idle)
            return 0.0f;

        arMode_ = mode == ModEnvMode::AR;
        if (attack != attackT_)
        {
            attackT_ = attack;
            attackCoef_ = envAttackCoef(attack, rate_);
        }
        if (decay != decayT_)
        {
            decayT_ = decay;
            decayCoef_ = envCoef(decay, rate_);
        }

        switch (stage_)
        {
            case Attack:
                level_ += (1.2f - level_) * attackCoef_;
                if (level_ >= 1.0f)
                {
                    level_ = 1.0f;
                    stage_ = arMode_ ? Hold : Decay;
                }
                break;
            case Hold:
                level_ = 1.0f;
                if (!arMode_) // mode switched to AD while holding
                    stage_ = Decay;
                break;
            case Decay:
                level_ += (-0.01f - level_) * decayCoef_;
                if (level_ <= 0.0f)
                {
                    level_ = 0.0f;
                    stage_ = Idle;
                }
                break;
            case Idle:
                break;
        }
        return level_;
    }

    bool active() const noexcept { return stage_ != Idle; }
    float level() const noexcept { return level_; }

private:
    double rate_ = 48000.0;
    Stage stage_ = Idle;
    bool arMode_ = false;
    float level_ = 0.0f;
    float attackCoef_ = 0.0f, decayCoef_ = 0.0f;
    float attackT_ = -1.0f, decayT_ = -1.0f;
};
} // namespace racso
