#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

#include "dsp/HalfBand.h"
#include "dsp/Voice.h"
#include "dsp/WaveBank.h"

using namespace racso;

namespace
{
constexpr double kPi = std::numbers::pi;

// Non-finite test that survives /fp:fast (inspects the exponent bits).
bool isFiniteBits(float v)
{
    return (std::bit_cast<std::uint32_t>(v) & 0x7f800000u) != 0x7f800000u;
}

const WaveBank& bank()
{
    static WaveBank b;
    return b;
}

// Open, clean patch: saw on osc1, LP12 at 20 kHz, instant attack, full sustain.
VoiceParams openSaw()
{
    VoiceParams p;
    p.wave[0] = p.wave[1] = Waveform::Saw;
    p.balance = 0.0f;
    p.fmode = FilterMode::LP12;
    p.cutoffHz = 20000.0f;
    p.res = 0.0f;
    p.driveDb = 0.0f;
    p.aenv.attack = 0.001f;
    p.aenv.decay = 0.1f;
    p.aenv.sustain = 1.0f;
    p.aenv.release = 0.1f;
    return p;
}

struct Stereo
{
    std::vector<float> l, r;
};

// Renders `seconds` of output in blocks of `block` samples (buffers are zeroed: render adds).
Stereo renderFor(Voice& v, const VoiceParams& p, double rate, double seconds, int block = 256,
                 const float* globalLfo = nullptr)
{
    const int total = static_cast<int>(rate * seconds);
    Stereo s{ std::vector<float>(static_cast<size_t>(total), 0.0f), std::vector<float>(static_cast<size_t>(total), 0.0f) };
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min(block, total - pos);
        v.render(s.l.data() + pos, s.r.data() + pos, n, p, globalLfo);
    }
    return s;
}

int risingZeroCrossings(const std::vector<float>& x, size_t from = 0)
{
    int count = 0;
    for (size_t i = std::max<size_t>(from, 1); i < x.size(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
            ++count;
    return count;
}

double rms(const std::vector<float>& x, size_t from = 0)
{
    double sq = 0.0;
    for (size_t i = from; i < x.size(); ++i)
        sq += static_cast<double>(x[i]) * x[i];
    return std::sqrt(sq / static_cast<double>(std::max<size_t>(x.size() - from, 1)));
}

float peak(const std::vector<float>& x, size_t from = 0)
{
    float m = 0.0f;
    for (size_t i = from; i < x.size(); ++i)
        m = std::max(m, std::abs(x[i]));
    return m;
}

float maxDelta(const std::vector<float>& x, size_t from, size_t to)
{
    float m = 0.0f;
    for (size_t i = std::max<size_t>(from, 1); i < std::min(to, x.size()); ++i)
        m = std::max(m, std::abs(x[i] - x[i - 1]));
    return m;
}

// Frequency measured from rising zero crossings over 1 s, after a 0.1 s settle.
double measureHz(const VoiceParams& p, double rate, int note = 69, float pitch = 69.0f)
{
    Voice v;
    v.prepare(rate, &bank());
    v.start(note, 1.0f, pitch, 1);
    renderFor(v, p, rate, 0.1);
    const Stereo s = renderFor(v, p, rate, 1.0);
    return risingZeroCrossings(s.l);
}
} // namespace

TEST_CASE("voice plays correct pitch", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    const VoiceParams p = openSaw();
    const double hz = measureHz(p, 48000.0);
    INFO("measured " << hz << " Hz");
    REQUIRE(std::abs(hz - 440.0) <= 2.0);
}

TEST_CASE("voice pitch is correct on both the 2x and the 1x path", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    const VoiceParams p = openSaw();
    for (const double rate : { 44100.0, 88200.0, 96000.0, 192000.0 })
    {
        const double hz = measureHz(p, rate);
        INFO("rate " << rate << ": measured " << hz << " Hz");
        REQUIRE(std::abs(hz - 440.0) <= 2.0);
    }
}

TEST_CASE("voice oversamples only below 96 kHz", "[voice]")
{
    Voice v;
    v.prepare(44100.0, &bank());
    REQUIRE(v.oversampling() == 2);
    REQUIRE(v.internalRate() == 88200.0);
    v.prepare(48000.0, &bank());
    REQUIRE(v.oversampling() == 2);
    v.prepare(95999.0, &bank());
    REQUIRE(v.oversampling() == 2);
    v.prepare(96000.0, &bank());
    REQUIRE(v.oversampling() == 1);
    REQUIRE(v.internalRate() == 96000.0);
    v.prepare(192000.0, &bank());
    REQUIRE(v.oversampling() == 1);
}

TEST_CASE("osc2 octave and fine offsets", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();
    p.balance = 1.0f; // osc1 off
    p.osc2Octave = 1;
    p.osc2Semi = 0;
    p.osc2FineCents = 0.0f;
    const double hz = measureHz(p, 48000.0);
    INFO("measured " << hz << " Hz");
    REQUIRE(std::abs(hz - 880.0) <= 2.0);

    // -12 semitones and +1200 cents cancel to 440.
    p.osc2Octave = 0;
    p.osc2Semi = -12;
    p.osc2FineCents = 100.0f * 12.0f; // not a real fine range, but exercises the cents term
    const double hz2 = measureHz(p, 48000.0);
    INFO("measured " << hz2 << " Hz");
    REQUIRE(std::abs(hz2 - 440.0) <= 2.0);
}

TEST_CASE("pitch modulation sources", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();

    SECTION("mod offset Osc1Pitch 0.5 = +12 st")
    {
        p.mod.v[static_cast<int>(ModDst::Osc1Pitch)] = 0.5f;
        REQUIRE(std::abs(measureHz(p, 48000.0) - 880.0) <= 2.0);
    }
    SECTION("bend in semitones")
    {
        p.bend = -12.0f;
        REQUIRE(std::abs(measureHz(p, 48000.0) - 220.0) <= 2.0);
    }
    SECTION("filter env to pitch at sustain 1 adds fenvToPitch semitones")
    {
        p.fenv.attack = 0.001f;
        p.fenv.sustain = 1.0f;
        p.fenvToPitch = 12.0f;
        REQUIRE(std::abs(measureHz(p, 48000.0) - 880.0) <= 2.0);
    }
    SECTION("mono LFO value comes from globalLfo when poly is off")
    {
        p.lfo[0].poly = false;
        p.lfoToPitch[0] = 12.0f;
        const float global[2] = { 1.0f, 0.0f };
        Voice v;
        v.prepare(48000.0, &bank());
        v.start(69, 1.0f, 69.0f, 1);
        renderFor(v, p, 48000.0, 0.1, 256, global);
        const Stereo s = renderFor(v, p, 48000.0, 1.0, 256, global);
        REQUIRE(std::abs(risingZeroCrossings(s.l) - 880.0) <= 2.0);
    }
}

TEST_CASE("glide moves pitch to the target in the given time", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    const VoiceParams p = openSaw();
    Voice v;
    v.prepare(48000.0, &bank());
    v.start(57, 1.0f, 57.0f, 1); // 220 Hz
    renderFor(v, p, 48000.0, 0.05);
    v.setTargetPitch(69.0f, 0.2f, GlideType::Time);
    renderFor(v, p, 48000.0, 0.25); // glide done
    const Stereo s = renderFor(v, p, 48000.0, 1.0);
    REQUIRE(std::abs(risingZeroCrossings(s.l) - 440.0) <= 2.0);
}

TEST_CASE("voice ends after release", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();
    p.aenv.release = 0.1f;
    Voice v;
    v.prepare(48000.0, &bank());
    v.start(60, 1.0f, 60.0f, 3);
    renderFor(v, p, 48000.0, 0.2);
    REQUIRE(v.active());
    REQUIRE(v.note() == 60);
    v.release();
    int samples = 0;
    float l = 0.0f, r = 0.0f;
    while (v.active() && samples < 48000)
    {
        l = r = 0.0f;
        v.render(&l, &r, 1, p, nullptr);
        ++samples;
    }
    INFO("idle after " << samples << " samples");
    REQUIRE_FALSE(v.active());
    REQUIRE(samples <= static_cast<int>(0.15 * 48000.0));
}

TEST_CASE("steal fades without click", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    const VoiceParams p = openSaw();
    constexpr double sr = 48000.0;
    Voice v;
    v.prepare(sr, &bank());
    v.start(45, 1.0f, 45.0f, 5);
    const Stereo before = renderFor(v, p, sr, 0.3);
    const float deltaBefore = maxDelta(before.l, before.l.size() / 2, before.l.size());
    REQUIRE(deltaBefore > 0.0f);

    v.steal();
    Stereo after{ std::vector<float>(480, 0.0f), std::vector<float>(480, 0.0f) };
    // Include the last pre-steal sample so the junction itself is checked.
    std::vector<float> joined{ before.l.back() };
    int idleAt = -1;
    for (int i = 0; i < 480; ++i)
    {
        v.render(&after.l[static_cast<size_t>(i)], &after.r[static_cast<size_t>(i)], 1, p, nullptr);
        joined.push_back(after.l[static_cast<size_t>(i)]);
        if (idleAt < 0 && !v.active())
            idleAt = i + 1;
    }
    const float deltaAfter = maxDelta(joined, 1, joined.size());
    INFO("max delta before " << deltaBefore << ", after steal " << deltaAfter << ", idle at " << idleAt);
    REQUIRE(deltaAfter < deltaBefore * 1.5f);
    REQUIRE(idleAt > 0);
    REQUIRE(idleAt <= static_cast<int>(0.005 * sr));
    REQUIRE(peak(after.l, static_cast<size_t>(idleAt) + 16) == 0.0f); // silent once idle
}

TEST_CASE("idle voice is silent, even at max resonance", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();
    p.fmode = FilterMode::LP24;
    p.res = 1.0f;
    p.driveDb = 24.0f;
    Voice v;
    v.prepare(48000.0, &bank());
    REQUIRE_FALSE(v.active());
    Stereo s = renderFor(v, p, 48000.0, 0.5);
    REQUIRE(peak(s.l) == 0.0f);
    REQUIRE(peak(s.r) == 0.0f);

    // After a note has finished, still silent.
    v.start(60, 1.0f, 60.0f, 7);
    renderFor(v, p, 48000.0, 0.1);
    v.release();
    renderFor(v, p, 48000.0, 0.5);
    REQUIRE_FALSE(v.active());
    s = renderFor(v, p, 48000.0, 0.5);
    REQUIRE(peak(s.l) == 0.0f);
    REQUIRE(peak(s.r) == 0.0f);
}

TEST_CASE("decimator rejects image band", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    constexpr double sr2x = 96000.0;
    constexpr int numOut = 24000;
    std::vector<float> in(2 * numOut), out(numOut);
    for (size_t i = 0; i < in.size(); ++i)
        in[i] = static_cast<float>(std::sin(2.0 * kPi * 30000.0 * static_cast<double>(i) / sr2x));
    HalfBandDecimator d;
    d.reset();
    d.process(in.data(), out.data(), numOut);
    const double r = rms(out, 1000);
    const double db = 20.0 * std::log10(r + 1e-30);
    INFO("image RMS " << db << " dBFS");
    REQUIRE(db < -60.0);

    // Every frequency above 26.2 kHz (folds to below 21.8 kHz) is attenuated by >= 70 dB.
    for (const double f : { 26300.0, 28000.0, 33000.0, 40000.0, 47000.0 })
    {
        for (size_t i = 0; i < in.size(); ++i)
            in[i] = static_cast<float>(std::sin(2.0 * kPi * f * static_cast<double>(i) / sr2x));
        d.reset();
        d.process(in.data(), out.data(), numOut);
        const double atten = 20.0 * std::log10(rms(out, 1000) / std::sqrt(0.5) + 1e-30);
        INFO("f " << f << ": " << atten << " dB");
        REQUIRE(atten < -70.0);
    }
}

TEST_CASE("decimator passes the audible band flat", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    constexpr double sr2x = 96000.0;
    constexpr int numOut = 24000;
    std::vector<float> in(2 * numOut), out(numOut);
    for (const double f : { 100.0, 1000.0, 10000.0, 20000.0 })
    {
        for (size_t i = 0; i < in.size(); ++i)
            in[i] = static_cast<float>(std::sin(2.0 * kPi * f * static_cast<double>(i) / sr2x));
        HalfBandDecimator d;
        d.reset();
        d.process(in.data(), out.data(), numOut);
        const double gain = 20.0 * std::log10(rms(out, 1000) / std::sqrt(0.5));
        INFO("f " << f << ": " << gain << " dB");
        REQUIRE(std::abs(gain) < 0.05);
    }
}

TEST_CASE("decimator is block-size independent", "[voice]")
{
    std::vector<float> in(2 * 1000);
    for (size_t i = 0; i < in.size(); ++i)
        in[i] = static_cast<float>(std::sin(0.01 * static_cast<double>(i * i % 977)));
    std::vector<float> a(1000), b(1000);
    HalfBandDecimator d;
    d.reset();
    d.process(in.data(), a.data(), 1000);
    d.reset();
    int pos = 0;
    for (const int n : { 1, 7, 128, 1, 300, 563 })
    {
        d.process(in.data() + 2 * pos, b.data() + pos, n);
        pos += n;
    }
    REQUIRE(pos == 1000);
    REQUIRE(a == b);
}

TEST_CASE("voice output finite at 44.1k and 192k", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    for (const double rate : { 44100.0, 192000.0 })
        for (const FilterMode mode : { FilterMode::LP24, FilterMode::BP, FilterMode::LP12 })
        {
            VoiceParams p = openSaw();
            p.fmode = mode;
            p.res = 1.0f;
            p.driveDb = 24.0f;
            p.ring = 1.0f;
            p.noise = 1.0f;
            p.balance = 0.5f;
            p.sync = true;
            p.osc2Semi = 7;
            p.cutoffHz = 800.0f;
            p.envAmt = 1.0f;
            p.lfoAmt = 1.0f;
            p.lfo[0].hz = 5.0f;
            Voice v;
            v.prepare(rate, &bank());
            v.start(48, 1.0f, 48.0f, 11);
            const Stereo s = renderFor(v, p, rate, 2.0, 333);
            bool finite = true;
            for (size_t i = 0; i < s.l.size(); ++i)
                finite = finite && isFiniteBits(s.l[i]) && isFiniteBits(s.r[i]);
            INFO("rate " << rate << " mode " << static_cast<int>(mode) << " peak " << peak(s.l));
            REQUIRE(finite);
            REQUIRE(peak(s.l) < 8.0f);
            REQUIRE(peak(s.l) > 0.01f);
        }
}

TEST_CASE("full-level saw with open filter peaks near -6 dBFS", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    const VoiceParams p = openSaw();
    Voice v;
    v.prepare(48000.0, &bank());
    v.start(45, 1.0f, 45.0f, 1);
    const Stereo s = renderFor(v, p, 48000.0, 0.5);
    const float pk = peak(s.l, 4800);
    INFO("peak " << pk);
    REQUIRE(pk > 0.4f);
    REQUIRE(pk < 0.62f);
    REQUIRE(std::abs(peak(s.r, 4800) - pk) < 0.01f); // centred
}

TEST_CASE("equal-power pan", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();
    auto levels = [&](const VoiceParams& vp) {
        Voice v;
        v.prepare(48000.0, &bank());
        v.start(57, 1.0f, 57.0f, 1);
        const Stereo s = renderFor(v, vp, 48000.0, 0.3);
        return std::pair{ rms(s.l, 4800), rms(s.r, 4800) };
    };
    const auto [cl, cr] = levels(p);
    p.pan = -1.0f;
    const auto [ll, lr] = levels(p);
    REQUIRE(lr < ll * 1e-3);
    // Equal power: centre per side is -3 dB of hard-panned.
    REQUIRE(std::abs(20.0 * std::log10(cl / ll) + 3.01) < 0.2);
    REQUIRE(std::abs(cl - cr) < cl * 1e-3);
    // Pan mod offset pushes it back to the centre.
    p.mod.v[static_cast<int>(ModDst::Pan)] = 1.0f;
    const auto [ml, mr] = levels(p);
    REQUIRE(std::abs(ml - mr) < ml * 1e-3);
}

TEST_CASE("velocity amount scales amplitude", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();
    auto level = [&](float vel) {
        Voice v;
        v.prepare(48000.0, &bank());
        v.start(57, vel, 57.0f, 1);
        return rms(renderFor(v, p, 48000.0, 0.3).l, 4800);
    };
    p.velAmp = 0.0f;
    REQUIRE(std::abs(level(0.25f) / level(1.0f) - 1.0) < 1e-3);
    p.velAmp = 1.0f;
    REQUIRE(std::abs(level(0.25f) / level(1.0f) - 0.25) < 1e-2);
}

TEST_CASE("cutoff mod offset darkens the sound", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();
    p.fmode = FilterMode::LP24;
    p.cutoffHz = 4000.0f;
    auto level = [&](const VoiceParams& vp) {
        Voice v;
        v.prepare(48000.0, &bank());
        v.start(45, 1.0f, 45.0f, 1);
        return rms(renderFor(v, vp, 48000.0, 0.3).l, 4800);
    };
    const double open = level(p);
    p.mod.v[static_cast<int>(ModDst::Cutoff)] = -1.0f; // -5 oct: 125 Hz, the 110 Hz fundamental only
    const double closed = level(p);
    INFO("open " << open << " closed " << closed);
    REQUIRE(closed < open * 0.8);
}

TEST_CASE("render is block-size independent", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();
    p.fmode = FilterMode::LP24;
    p.cutoffHz = 1500.0f;
    p.res = 0.6f;
    p.envAmt = 0.5f;
    p.lfoAmt = 0.3f;
    p.lfo[0].hz = 3.0f;
    p.noise = 0.3f;
    for (const double rate : { 48000.0, 96000.0 })
    {
        Voice a, b;
        a.prepare(rate, &bank());
        b.prepare(rate, &bank());
        a.start(50, 0.8f, 50.0f, 9);
        b.start(50, 0.8f, 50.0f, 9);
        const Stereo sa = renderFor(a, p, rate, 0.5, 1037);
        const Stereo sb = renderFor(b, p, rate, 0.5, 1);
        float maxDiff = 0.0f;
        for (size_t i = 0; i < sa.l.size(); ++i)
            maxDiff = std::max({ maxDiff, std::abs(sa.l[i] - sb.l[i]), std::abs(sa.r[i] - sb.r[i]) });
        INFO("rate " << rate << " max diff " << maxDiff);
        REQUIRE(maxDiff < 1e-5f);
    }
}

TEST_CASE("white noise level is the same at every host rate", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();
    p.balance = 0.0f;
    p.wave[0] = Waveform::Sine;
    p.shape[0] = 0.0f;
    p.noise = 1.0f;
    p.noiseType = NoiseType::White;
    // Band-pass 1-4 kHz: keeps the measurement inside the audible band (so the extra noise
    // bandwidth of the 1x path at 96/192 kHz is excluded) and removes the ~1 Hz sine of the
    // oscillator (there is no oscillator mute other than the balance, which only crossfades).
    p.fmode = FilterMode::BP;
    p.cutoffHz = 2000.0f;
    p.sepOct = 2.0f;
    double ref = 0.0;
    for (const double rate : { 48000.0, 44100.0, 96000.0, 192000.0 })
    {
        Voice v;
        v.prepare(rate, &bank());
        v.start(0, 1.0f, -36.0f, 13); // ~1 Hz sine: effectively silent
        renderFor(v, p, rate, 0.05);
        const double r = rms(renderFor(v, p, rate, 1.0).l);
        if (rate == 48000.0)
            ref = r;
        const double db = 20.0 * std::log10(r / ref);
        INFO("rate " << rate << ": noise RMS " << r << " (" << db << " dB re 48k)");
        REQUIRE(std::abs(db) < 0.75);
    }
}

TEST_CASE("start hashes small seeds so voices differ", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();
    p.noise = 1.0f;
    p.balance = 0.0f;
    Voice a, b;
    a.prepare(48000.0, &bank());
    b.prepare(48000.0, &bank());
    a.start(60, 1.0f, 60.0f, 0);
    b.start(60, 1.0f, 60.0f, 1);
    REQUIRE(std::abs(a.randomPerNote()) > 1e-3f);
    REQUIRE(std::abs(b.randomPerNote()) > 1e-3f);
    REQUIRE(a.randomPerNote() != b.randomPerNote());
    const Stereo sa = renderFor(a, p, 48000.0, 0.05);
    const Stereo sb = renderFor(b, p, 48000.0, 0.05);
    REQUIRE(sa.l != sb.l);
}

TEST_CASE("pan offset shifts the voice's pan", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    const VoiceParams p = openSaw();
    auto energy = [&](float offset) {
        Voice v;
        v.prepare(48000.0, &bank());
        v.setPanOffset(offset);
        v.start(60, 1.0f, 60.0f, 1);
        const Stereo s = renderFor(v, p, 48000.0, 0.1);
        return std::pair{ rms(s.l), rms(s.r) };
    };
    const auto left = energy(-1.0f);
    const auto right = energy(1.0f);
    const auto mid = energy(0.0f);
    REQUIRE(left.first > 100.0 * left.second);
    REQUIRE(right.second > 100.0 * right.first);
    REQUIRE(std::abs(mid.first - mid.second) < 0.01 * mid.first);
    // The offset adds to the block pan and is clamped.
    VoiceParams q = p;
    q.pan = 0.8f;
    Voice v;
    v.prepare(48000.0, &bank());
    v.setPanOffset(0.8f);
    v.start(60, 1.0f, 60.0f, 1);
    const Stereo s = renderFor(v, q, 48000.0, 0.1);
    REQUIRE(rms(s.r) > 100.0 * rms(s.l));
}

TEST_CASE("setLfoSeed gives free-running LFOs distinct sequences", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    VoiceParams p = openSaw();
    p.lfo[0].wave = LfoWave::SampleHold;
    p.lfo[0].retrig = false;
    auto lfoAfterStart = [&](uint32_t seed, bool useSeed) {
        Voice v;
        v.prepare(48000.0, &bank());
        if (useSeed)
            v.setLfoSeed(seed);
        renderFor(v, p, 48000.0, 0.005); // idle: publishes retrig = false
        v.start(60, 1.0f, 60.0f, 7);
        renderFor(v, p, 48000.0, 0.05);
        return v.lfoValue(0);
    };
    REQUIRE(lfoAfterStart(1, true) != lfoAfterStart(2, true));
    REQUIRE(lfoAfterStart(3, true) == lfoAfterStart(3, true));
}

TEST_CASE("oscillator pitch override glides and survives retrigger only via the caller", "[voice]")
{
    juce::ScopedNoDenormals noDenormals;
    const VoiceParams p = openSaw();
    Voice v;
    v.prepare(48000.0, &bank());
    v.start(48, 1.0f, 48.0f, 1);
    REQUIRE(v.oscPitch(0) == 48.0f);
    v.setOscPitch(1, 60.0f, 0.1f, GlideType::Time);
    renderFor(v, p, 48000.0, 0.05);
    REQUIRE(v.oscPitch(1) > 48.5f);
    REQUIRE(v.oscPitch(1) < 59.5f);
    REQUIRE(v.oscPitch(0) == 48.0f); // osc 1 not overridden: follows the voice pitch
    renderFor(v, p, 48000.0, 0.06);
    REQUIRE(std::abs(v.oscPitch(1) - 60.0f) < 0.05f);
    v.setOscPitch(0, 52.0f); // immediate
    REQUIRE(v.oscPitch(0) == 52.0f);
    v.setTargetPitch(50.0f, 0.0f, GlideType::Time); // clears overrides
    REQUIRE(v.oscPitch(0) == 50.0f);
    REQUIRE(v.oscPitch(1) == 50.0f);
}
