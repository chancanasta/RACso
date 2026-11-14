#include "dsp/Voice.h"

#include "dsp/ModMatrix.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace racso
{
namespace
{
// Integer hash (splitmix-style finaliser): spreads small seeds (voice indices) over all 32 bits.
uint32_t mix32(uint32_t x) noexcept
{
    x += 0x9E3779B9u;
    x ^= x >> 16;
    x *= 0x21F0AAADu;
    x ^= x >> 15;
    x *= 0x735A2D97u;
    x ^= x >> 15;
    return x;
}

float toBipolar(uint32_t h) noexcept
{
    return static_cast<float>(static_cast<int32_t>(h)) * (1.0f / 2147483648.0f);
}

// 2^oct, skipping the exp2 for the (common) unmodulated case.
float octMul(float oct) noexcept
{
    return oct == 0.0f ? 1.0f : std::exp2(oct);
}

float clamp01(float x) noexcept
{
    return std::clamp(x, 0.0f, 1.0f);
}

constexpr float kStealSeconds = 0.003f;
constexpr double kControlRateHz = 12000.0;
} // namespace

void Voice::prepare(double hostRate, const WaveBank* bank)
{
    bank_ = bank;
    hostRate_ = hostRate;
    os_ = hostRate < 96000.0 ? 2 : 1;
    internalRate_ = hostRate * os_;
    ctrlInterval_ = std::clamp(static_cast<int>(std::lround(internalRate_ / kControlRateHz)), 1, 32);
    ctrlRate_ = internalRate_ / ctrlInterval_;
    ctrlCountdown_ = 0;

    aenv_.prepare(internalRate_);
    fenv_.prepare(ctrlRate_);
    menv_.prepare(ctrlRate_);
    for (int i = 0; i < 2; ++i)
    {
        lfo_[i].prepare(ctrlRate_);
        lfo_[i].reset(mix32(0xA5A5u + static_cast<uint32_t>(i)));
        osc_[i].reset();
        wave_[i] = Waveform::Saw;
        if (bank_ != nullptr)
            osc_[i].setWave(wave_[i], *bank_);
    }
    filter_.prepare(internalRate_);
    decim_.reset();
    noiseNorm_ = static_cast<float>(std::sqrt(internalRate_ / 48000.0));
    note_ = -1;
}

void Voice::start(int note, float velocity, float pitchSemis, uint32_t seed)
{
    const bool fromIdle = !active();
    const uint32_t h0 = mix32(seed);
    const uint32_t h1 = mix32(h0 ^ 0x1u);
    const uint32_t h2 = mix32(h0 ^ 0x2u);
    const uint32_t h3 = mix32(h0 ^ 0x3u);
    const uint32_t h4 = mix32(h0 ^ 0x4u);
    const uint32_t h5 = mix32(h0 ^ 0x5u);

    note_ = note;
    velocity_ = clamp01(velocity);
    random_ = toBipolar(h0);
    pitch_ = targetPitch_ = pitchSemis;
    glideStep_ = 0.0;
    oscOverride_[0] = oscOverride_[1] = false;

    if (fromIdle)
    {
        // Clean start: no leftover filter / decimator state (a max-resonance filter could
        // otherwise ring on from its state), fresh phases and noise, envelopes from zero.
        filter_.reset();
        decim_.reset();
        osc_[0].reset(static_cast<double>(h1 >> 8) * (1.0 / 16777216.0));
        osc_[1].reset(static_cast<double>(h2 >> 8) * (1.0 / 16777216.0));
        noise_.seed(h3);
        fenv_.prepare(ctrlRate_);
        menv_.prepare(ctrlRate_);
        fenvVal_ = menvVal_ = 0.0f; // mod sources must not carry over from the previous note
        ctrlCountdown_ = 0;          // control tick on the very first sample
    }
    // Table pointers of an idle voice may be stale (custom set republished meanwhile).
    osc_[0].refreshTables();
    osc_[1].refreshTables();

    // LFO retrig comes from the last rendered params (the engine renders every voice with the
    // same snapshot). A retriggered LFO gets a fresh seeded random sequence; a free-running one
    // keeps its phase and sequence.
    for (int i = 0; i < 2; ++i)
    {
        if (lfoRetrig_[i])
            lfo_[i].reset(i == 0 ? h4 : h5);
        lfo_[i].noteOn(lfoRetrig_[i]);
    }

    aenv_.noteOn();
    fenv_.noteOn();
    menv_.noteOn();
}

void Voice::setTargetPitch(float semis, float glideSeconds, GlideType type)
{
    targetPitch_ = semis;
    oscOverride_[0] = oscOverride_[1] = false;
    const double dist = static_cast<double>(semis) - pitch_;
    const double seconds = type == GlideType::Rate ? static_cast<double>(glideSeconds) * std::abs(dist) / 12.0
                                                   : static_cast<double>(glideSeconds);
    const double ticks = seconds * ctrlRate_;
    if (glideSeconds <= 0.0f || ticks < 1.0)
    {
        pitch_ = targetPitch_;
        glideStep_ = 0.0;
        return;
    }
    glideStep_ = dist / ticks;
}

void Voice::setOscPitch(int osc, float semis, float glideSeconds, GlideType type)
{
    const int i = std::clamp(osc, 0, 1);
    const double from = oscOverride_[i] ? oscCur_[i] : pitch_;
    oscOverride_[i] = true;
    oscTarget_[i] = semis;
    const double dist = static_cast<double>(semis) - from;
    const double seconds = type == GlideType::Rate ? static_cast<double>(glideSeconds) * std::abs(dist) / 12.0
                                                   : static_cast<double>(glideSeconds);
    const double ticks = seconds * ctrlRate_;
    if (glideSeconds <= 0.0f || ticks < 1.0)
    {
        oscCur_[i] = oscTarget_[i];
        oscStep_[i] = 0.0;
        return;
    }
    oscCur_[i] = from;
    oscStep_[i] = dist / ticks;
}

void Voice::setLfoSeed(uint32_t seed) noexcept
{
    for (int i = 0; i < 2; ++i)
        lfo_[i].reset(mix32(seed * 2u + static_cast<uint32_t>(i) + 0xA5A5u));
}

void Voice::release()
{
    aenv_.noteOff();
    fenv_.noteOff();
    menv_.noteOff();
}

void Voice::steal()
{
    aenv_.fastRelease(kStealSeconds);
}

void Voice::computeModOffsets(const VoiceParams& p) noexcept
{
    constexpr int kSrc = static_cast<int>(ModSrc::Count);
    constexpr int kDst = static_cast<int>(ModDst::Count);
    if (p.matrix == nullptr)
    {
        modOff_ = p.mod;
        return;
    }

    // Per-voice sources come from the previous control tick (the amp envelope from the latest
    // sample): one tick (~83 us) of latency, no ordering dependency inside the tick.
    float src[kSrc];
    std::copy(p.globalSrc, p.globalSrc + kSrc, src);
    src[static_cast<int>(ModSrc::FiltEnv)] = fenvVal_;
    src[static_cast<int>(ModSrc::AmpEnv)] = aenv_.level();
    src[static_cast<int>(ModSrc::ModEnv)] = menvVal_;
    src[static_cast<int>(ModSrc::Velocity)] = velocity_;
    src[static_cast<int>(ModSrc::KeyPitch)] = std::clamp(static_cast<float>(pitch_ - 60.0) / 60.0f, -1.0f, 1.0f);
    src[static_cast<int>(ModSrc::RandomPerNote)] = random_;
    if (p.lfo[0].poly)
        src[static_cast<int>(ModSrc::Lfo1)] = lfoVal_[0];
    if (p.lfo[1].poly)
        src[static_cast<int>(ModSrc::Lfo2)] = lfoVal_[1];
    src[static_cast<int>(ModSrc::None)] = 0.0f;

    p.matrix->computeVoice(src, modOff_);
    for (int i = 0; i < kDst; ++i)
        modOff_.v[i] += p.mod.v[i];
}

void Voice::controlTick(const VoiceParams& p, const float* globalLfo) noexcept
{
    computeModOffsets(p);
    auto mod = [this](ModDst d) noexcept { return modOff_.v[static_cast<int>(d)]; };

    // Glide (linear in semitones).
    if (glideStep_ != 0.0)
    {
        pitch_ += glideStep_;
        if ((glideStep_ > 0.0 && pitch_ >= targetPitch_) || (glideStep_ < 0.0 && pitch_ <= targetPitch_))
        {
            pitch_ = targetPitch_;
            glideStep_ = 0.0;
        }
    }

    for (int i = 0; i < 2; ++i)
    {
        if (oscOverride_[i] && oscStep_[i] != 0.0)
        {
            oscCur_[i] += oscStep_[i];
            if ((oscStep_[i] > 0.0 && oscCur_[i] >= oscTarget_[i]) || (oscStep_[i] < 0.0 && oscCur_[i] <= oscTarget_[i]))
            {
                oscCur_[i] = oscTarget_[i];
                oscStep_[i] = 0.0;
            }
        }
    }

    // Velocity -> envelope times: scale = 4^(amt * (1 - 2 vel)) for attack (vel 1 -> x1/4,
    // vel 0 -> x4, vel 0.5 -> x1 at amount 1) and the inverse direction for release.
    const float v = velocity_;
    const float atkScale = std::exp2(2.0f * clamp01(p.velAttack) * (1.0f - 2.0f * v));
    const float relScale = std::exp2(2.0f * clamp01(p.velRelease) * (2.0f * v - 1.0f));
    const float repeatMul = octMul(3.0f * mod(ModDst::EnvRepeatRate));

    EnvParams fe = p.fenv;
    fe.velAttackScale = atkScale;
    fe.velReleaseScale = relScale;
    fe.repeatHz *= repeatMul;
    fenvVal_ = fenv_.process(fe);

    aenvParams_ = p.aenv;
    aenvParams_.velAttackScale = atkScale;
    aenvParams_.velReleaseScale = relScale;
    aenvParams_.repeatHz *= repeatMul;

    menvVal_ = menv_.process(p.menvA, p.menvD, p.menvMode);

    for (int i = 0; i < 2; ++i)
    {
        const LfoParams& lp = p.lfo[i];
        if (lp.poly)
        {
            const float rate = lp.hz * octMul(3.0f * mod(i == 0 ? ModDst::Lfo1Rate : ModDst::Lfo2Rate));
            lfoVal_[i] = lfo_[i].process(rate, lp.wave, lp.fade);
        }
        else
            lfoVal_[i] = globalLfo != nullptr ? globalLfo[i] : 0.0f;
    }

    // Oscillator pitch.
    const float common = p.bend + p.fenvToPitch * fenvVal_ + p.lfoToPitch[0] * lfoVal_[0] + p.lfoToPitch[1] * lfoVal_[1];
    const double base0 = oscOverride_[0] ? oscCur_[0] : pitch_;
    const double base1 = oscOverride_[1] ? oscCur_[1] : pitch_;
    const double keyPitch = (oscOverride_[0] || oscOverride_[1]) ? 0.5 * (base0 + base1) : pitch_;
    const double off2 = 12.0 * p.osc2Octave + p.osc2Semi + 0.01 * p.osc2FineCents;
    const double semis0 = base0 + common + 24.0 * mod(ModDst::Osc1Pitch);
    const double semis1 = base1 + off2 + common + 24.0 * mod(ModDst::Osc2Pitch);
    const double hzToInc = 440.0 / internalRate_;
    inc_[0] = std::clamp(hzToInc * std::exp2((semis0 - 69.0) / 12.0), 0.0, 0.45);
    inc_[1] = std::clamp(hzToInc * std::exp2((semis1 - 69.0) / 12.0), 0.0, 0.45);
    sync_ = p.sync;

    osc_[0].setShape(clamp01(p.shape[0] + mod(ModDst::Osc1Shape)));
    osc_[1].setShape(clamp01(p.shape[1] + mod(ModDst::Osc2Shape)));
    osc_[0].setPulseWidth(clamp01(p.pw[0] + mod(ModDst::Osc1PW)));
    osc_[1].setPulseWidth(clamp01(p.pw[1] + mod(ModDst::Osc2PW)));

    // Mix (kMixGain folded in).
    const float bal = clamp01(p.balance + mod(ModDst::OscMix));
    g1_ = (1.0f - bal) * kMixGain;
    g2_ = bal * kMixGain;
    ringGain_ = clamp01(p.ring + mod(ModDst::RingLevel)) * kMixGain;
    noise_.setType(p.noiseType);
    const float noiseNorm = p.noiseType == NoiseType::White ? noiseNorm_ : 1.0f;
    noiseGain_ = clamp01(p.noise + mod(ModDst::NoiseLevel)) * noiseNorm * kMixGain;

    // Filter.
    const float velEnv = 1.0f - clamp01(p.velEnvAmt) * (1.0f - v);
    const float cutOct = p.keytrack * static_cast<float>(keyPitch - 60.0) / 12.0f
                         + p.envAmt * 5.0f * fenvVal_ * velEnv
                         + p.lfoAmt * 3.0f * lfoVal_[p.lfoSrc == 1 ? 1 : 0]
                         + 5.0f * mod(ModDst::Cutoff);
    const float cutoff = std::clamp(p.cutoffHz * octMul(cutOct), 10.0f, static_cast<float>(0.45 * internalRate_));
    const float res = clamp01(p.res + mod(ModDst::Resonance));
    const float sep = std::clamp(p.sepOct + 3.0f * mod(ModDst::Separation), -3.0f, 3.0f);
    float drive = std::clamp(p.driveDb + 24.0f * mod(ModDst::Drive), 0.0f, 24.0f);
    if (drive <= 0.01f)
        drive = 0.0f; // exactly linear input path
    filter_.set(p.fmode, cutoff, res, sep, drive);

    // Amplitude and pan.
    const float velGain = 1.0f - clamp01(p.velAmp) * (1.0f - v);
    const float ampLevel = clamp01(1.0f + mod(ModDst::AmpLevel));
    ampGain_ = velGain * ampLevel * kOutGain;
    const float pan = std::clamp(p.pan + panOffset_ + mod(ModDst::Pan), -1.0f, 1.0f);
    const float angle = (pan + 1.0f) * (std::numbers::pi_v<float> * 0.25f);
    panL_ = std::cos(angle);
    panR_ = std::sin(angle);
}

float Voice::renderInternalSample(const VoiceParams& p, const float* globalLfo) noexcept
{
    if (ctrlCountdown_ <= 0)
    {
        controlTick(p, globalLfo);
        ctrlCountdown_ = ctrlInterval_;
    }
    --ctrlCountdown_;

    // Hard sync: master first, then restart the slave at the master's sub-sample wrap point.
    const float o1 = osc_[0].process(inc_[0]);
    if (sync_ && osc_[0].wrapped())
        osc_[1].hardSync(osc_[0].fracSinceWrap(), inc_[1]);
    const float o2 = osc_[1].process(inc_[1]);

    float x = g1_ * o1 + g2_ * o2 + ringGain_ * (o1 * o2);
    if (noiseGain_ != 0.0f)
        x += noiseGain_ * noise_.process();

    const float y = filter_.process(x);
    return y * aenv_.process(aenvParams_) * ampGain_;
}

void Voice::render(float* L, float* R, int n, const VoiceParams& p, const float* globalLfo)
{
    lfoRetrig_[0] = p.lfo[0].retrig;
    lfoRetrig_[1] = p.lfo[1].retrig;
    if (!active() || bank_ == nullptr)
        return; // idle: no filter run (a max-res filter could self-start), exact silence

    for (int i = 0; i < 2; ++i)
    {
        if (p.wave[i] != wave_[i])
        {
            wave_[i] = p.wave[i];
            osc_[i].setWave(wave_[i], *bank_); // also resolves the tables
        }
        else
            osc_[i].refreshTables();
    }

    float internal[2 * kChunk];
    float mono[kChunk], gl[kChunk], gr[kChunk];

    for (int pos = 0; pos < n; pos += kChunk)
    {
        const int m = std::min(kChunk, n - pos);
        int produced = 0; // output samples generated before the voice went idle
        for (; produced < m && active(); ++produced)
        {
            if (os_ == 2)
            {
                internal[2 * produced] = renderInternalSample(p, globalLfo);
                internal[2 * produced + 1] = renderInternalSample(p, globalLfo);
            }
            else
                internal[produced] = renderInternalSample(p, globalLfo);
            gl[produced] = panL_; // pan in effect at this output sample
            gr[produced] = panR_;
        }
        for (int j = produced; j < m; ++j) // went idle: let the decimator see silence
        {
            internal[os_ * j] = 0.0f;
            if (os_ == 2)
                internal[2 * j + 1] = 0.0f;
            gl[j] = panL_;
            gr[j] = panR_;
        }

        if (os_ == 2)
            decim_.process(internal, mono, m);
        else
            std::copy(internal, internal + m, mono);

        for (int j = 0; j < m; ++j)
        {
            L[pos + j] += mono[j] * gl[j];
            R[pos + j] += mono[j] * gr[j];
        }

        if (!active())
            break;
    }
}
} // namespace racso
