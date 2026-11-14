#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

#include "TestProcessor.h"
#include "dsp/Engine.h"
#include "dsp/FloatChecks.h"
#include "dsp/ParamSnapshot.h"
#include "dsp/Params.h"
#include "dsp/fx/Chorus.h"
#include "dsp/fx/FdnReverb.h"
#include "dsp/fx/FxCommon.h"
#include "dsp/fx/FxParams.h"
#include "dsp/fx/StereoDelay.h"

using namespace racso;

namespace
{
bool allFinite(const std::vector<float>& x)
{
    return std::all_of(x.begin(), x.end(), [](float v) { return isFiniteBits(v); }); // racso::isFiniteBits
}

double rms(const std::vector<float>& x, size_t from = 0, size_t to = 0)
{
    if (to == 0 || to > x.size())
        to = x.size();
    double s = 0.0;
    for (size_t i = from; i < to; ++i)
        s += static_cast<double>(x[i]) * x[i];
    return to > from ? std::sqrt(s / static_cast<double>(to - from)) : 0.0;
}

// Uniform interface over the three effects so every test can be run for each one.
enum class Kind { Chorus, Delay, Reverb };

struct Fx
{
    Kind kind;
    FxParams p;
    Chorus chorus;
    StereoDelay delay;
    FdnReverb reverb;
    fx::EnvelopeFollower env;
    float envValue = 0.0f;
    float mixOffset = 0.0f;

    Fx(Kind k, double sr, int block) : kind(k)
    {
        chorus.prepare(sr, block);
        delay.prepare(sr, block);
        reverb.prepare(sr, block);
        env.prepare(sr);
        p.chorus.on = k == Kind::Chorus;
        p.delay.on = k == Kind::Delay;
        p.reverb.on = k == Kind::Reverb;
        p.delay.sync = false;
    }

    void setMix(float m) { p.chorus.mix = p.delay.mix = p.reverb.mix = m; }

    void setOn(bool on)
    {
        p.chorus.on = kind == Kind::Chorus && on;
        p.delay.on = kind == Kind::Delay && on;
        p.reverb.on = kind == Kind::Reverb && on;
    }

    // Processes in chunks of `chunk` samples (the engine uses <= 32); the dry-signal envelope is
    // updated per chunk like the engine does.
    void process(std::vector<float>& L, std::vector<float>& R, int chunk = 32)
    {
        const int n = static_cast<int>(L.size());
        for (int pos = 0; pos < n; pos += chunk)
        {
            const int m = std::min(chunk, n - pos);
            float* l = L.data() + pos;
            float* r = R.data() + pos;
            envValue = env.process(l, r, m);
            switch (kind)
            {
                case Kind::Chorus: chorus.process(l, r, m, p.chorus, mixOffset); break;
                case Kind::Delay: delay.process(l, r, m, p.delay, mixOffset, envValue); break;
                case Kind::Reverb: reverb.process(l, r, m, p.reverb, mixOffset); break;
            }
        }
    }
};

std::vector<float> sine(int n, double hz, double sr, float amp = 0.5f, int from = 0)
{
    std::vector<float> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        x[static_cast<size_t>(i)] = amp * static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * (i + from) / sr));
    return x;
}

std::vector<float> noise(int n, float amp, unsigned seed = 1234)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> d(-amp, amp);
    std::vector<float> x(static_cast<size_t>(n));
    for (auto& v : x)
        v = d(rng);
    return x;
}

float maxAbs(const std::vector<float>& x)
{
    float m = 0.0f;
    for (float v : x)
        m = std::max(m, std::abs(v));
    return m;
}

float maxDelta(const std::vector<float>& x, size_t from, size_t to)
{
    float m = 0.0f;
    for (size_t i = std::max<size_t>(from, 1); i < to && i < x.size(); ++i)
        m = std::max(m, std::abs(x[i] - x[i - 1]));
    return m;
}
} // namespace

TEST_CASE("mix zero is transparent", "[fx]")
{
    const double sr = 48000.0;
    for (Kind k : { Kind::Chorus, Kind::Delay, Kind::Reverb })
    {
        Fx f(k, sr, 256);
        f.setMix(0.0f);
        f.p.delay.duck = 0.5f;
        auto inL = noise(20000, 0.5f, 1), inR = noise(20000, 0.5f, 2);
        auto L = inL, R = inR;
        f.process(L, R);
        float err = 0.0f;
        for (size_t i = 0; i < L.size(); ++i)
            err = std::max({ err, std::abs(L[i] - inL[i]), std::abs(R[i] - inR[i]) });
        INFO("kind " << static_cast<int>(k) << " max error " << err);
        REQUIRE(err < 1.0e-6f);
    }
}

TEST_CASE("mix offset is added and clamped", "[fx]")
{
    const double sr = 48000.0;
    Fx f(Kind::Delay, sr, 256);
    f.p.delay.timeL = f.p.delay.timeR = 0.05f;
    f.p.delay.feedback = 0.0f;
    f.setMix(0.0f);
    f.mixOffset = 2.0f; // clamps to 1: full send
    std::vector<float> L(4800, 0.0f), R(4800, 0.0f);
    L[0] = R[0] = 1.0f;
    f.process(L, R);
    REQUIRE(std::abs(L[0] - 1.0f) < 1.0e-3f); // dry stays at unity
    REQUIRE(std::abs(L[2400] - 1.0f) < 1.0e-3f); // 50 ms echo at full level (offset 2 clamped to mix 1)

    Fx g(Kind::Delay, sr, 256);
    g.p.delay.timeL = g.p.delay.timeR = 0.05f;
    g.p.delay.feedback = 0.0f;
    g.setMix(0.4f);
    g.mixOffset = -0.1f; // 0.3
    std::vector<float> L2(4800, 0.0f), R2(4800, 0.0f);
    L2[0] = R2[0] = 1.0f;
    g.process(L2, R2);
    REQUIRE(std::abs(L2[2400] - 0.3f) < 1.0e-3f);
}

TEST_CASE("bypass crossfade has no step", "[fx]")
{
    const double sr = 48000.0;
    for (Kind k : { Kind::Chorus, Kind::Delay, Kind::Reverb })
    {
        for (bool turnOn : { true, false })
        {
            Fx f(k, sr, 256);
            f.setMix(1.0f);
            f.p.delay.timeL = f.p.delay.timeR = 0.0123f;
            f.p.delay.feedback = 0.3f;
            f.setOn(!turnOn);

            const int settle = 48000, tail = 9600;
            auto a = sine(settle, 100.0, sr);
            auto aR = a;
            f.process(a, aR); // steady state in the starting configuration
            f.setOn(turnOn);
            auto b = sine(tail, 100.0, sr, 0.5f, settle);
            auto bR = b;
            f.process(b, bR);

            // Steady-state references: the same effect fully on, and the dry sine.
            Fx on(k, sr, 256);
            on.setMix(1.0f);
            on.p.delay.timeL = on.p.delay.timeR = 0.0123f;
            on.p.delay.feedback = 0.3f;
            auto r = sine(settle, 100.0, sr);
            auto rR = r;
            on.process(r, rR);
            const auto dry = sine(settle, 100.0, sr);
            const float ref = std::max(maxDelta(r, settle - 4800, settle), maxDelta(dry, 0, settle));

            std::vector<float> all(a.end() - 4800, a.end());
            all.insert(all.end(), b.begin(), b.end());
            const float worst = maxDelta(all, 0, all.size());
            INFO("kind " << static_cast<int>(k) << " turnOn " << turnOn << " worst " << worst << " steady " << ref);
            REQUIRE(worst < 2.0f * ref);
        }
    }
}

TEST_CASE("bypass fades a loud reverb tail instead of cutting it", "[fx]")
{
    const double sr = 48000.0;
    Fx faded(Kind::Reverb, sr, 256), kept(Kind::Reverb, sr, 256);
    for (Fx* f : { &faded, &kept })
    {
        f->setMix(1.0f);
        f->p.reverb.decay = 5.0f;
    }
    auto a = noise(24000, 0.5f);
    auto aR = a, a2 = a, a2R = a;
    faded.process(a, aR);
    kept.process(a2, a2R);
    faded.setOn(false);
    std::vector<float> b(4800, 0.0f), bR(4800, 0.0f), b2(4800, 0.0f), b2R(4800, 0.0f);
    faded.process(b, bR);
    kept.process(b2, b2R);
    const float tailLevel = static_cast<float>(rms(a, 20000, 24000));
    REQUIRE(tailLevel > 0.01f);
    // The fading output is the same tail times a gain ramping 1 -> 0 over 10 ms: sample-to-sample
    // steps stay about as large as the tail's own, never the whole tail level in one step.
    REQUIRE(maxDelta(b, 0, 480) < 1.2f * maxDelta(b2, 0, 480));
    REQUIRE(std::abs(b[0]) < 4.0f * std::abs(b2[0]) + 1.0e-3f);
    REQUIRE(rms(b, 960, b.size()) < 1.0e-6); // then silent: state cleared
}

TEST_CASE("delay time accurate", "[fx]")
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        Fx f(Kind::Delay, sr, 256);
        f.p.delay.timeL = f.p.delay.timeR = 0.25f;
        f.p.delay.feedback = 0.0f;
        f.setMix(1.0f);
        const int n = static_cast<int>(sr);
        std::vector<float> L(static_cast<size_t>(n), 0.0f), R(static_cast<size_t>(n), 0.0f);
        L[0] = R[0] = 1.0f;
        f.process(L, R, 37);
        size_t peak = 100; // skip the dry impulse at 0
        for (size_t i = 100; i < L.size(); ++i)
            if (std::abs(L[i]) > std::abs(L[peak]))
                peak = i;
        const double expect = 0.25 * sr;
        INFO("sr " << sr << " peak at " << peak << " expected " << expect);
        REQUIRE(std::abs(static_cast<double>(peak) - expect) <= 1.0);
        REQUIRE(std::abs(L[peak]) > 0.9f);
        REQUIRE(std::abs(R[peak]) > 0.9f);
    }
}

TEST_CASE("smoothed values converge exactly at large magnitudes", "[fx]")
{
    // float32 one-pole updates stall short of large targets; the state must reach them exactly.
    fx::Smoothed s;
    s.snap(100.0f);
    const float coef = fx::onePoleCoef(192000.0, 0.07);
    float v = 0.0f;
    for (int i = 0; i < 192000 * 10; ++i)
        v = s.next(384000.0f, coef);
    REQUIRE(v == 384000.0f);
    for (int i = 0; i < 192000 * 10; ++i)
        v = s.next(12000.0f, coef);
    REQUIRE(v == 12000.0f);
}

TEST_CASE("delay time converges to the exact target after a change", "[fx]")
{
    struct Case { double sr; float from, to; };
    for (const Case c : { Case { 48000.0, 0.1f, 0.25f }, Case { 48000.0, 0.01f, 1.9f }, Case { 96000.0, 0.3f, 1.7f },
                          Case { 192000.0, 0.5f, 2.0f }, Case { 192000.0, 1.9f, 0.0011f } })
    {
        Fx f(Kind::Delay, c.sr, 256);
        f.p.delay.timeL = f.p.delay.timeR = c.from;
        f.p.delay.feedback = 0.0f;
        f.setMix(1.0f);
        std::vector<float> warm(static_cast<size_t>(c.sr * 0.5), 0.0f), warmR = warm;
        f.process(warm, warmR);
        f.p.delay.timeL = c.to;        // L and R converge to different times
        f.p.delay.timeR = c.to * 0.5f;
        std::vector<float> settle(static_cast<size_t>(c.sr * 8.0), 0.0f), settleR = settle;
        f.process(settle, settleR);

        const size_t n = static_cast<size_t>(c.sr * 2.2);
        std::vector<float> L(n, 0.0f), R(n, 0.0f);
        L[0] = R[0] = 1.0f;
        f.process(L, R);
        auto peak = [](const std::vector<float>& x)
        {
            size_t pk = 100;
            for (size_t i = 100; i < x.size(); ++i)
                if (std::abs(x[i]) > std::abs(x[pk]))
                    pk = i;
            return pk;
        };
        const double expectL = std::max(static_cast<double>(c.to) * c.sr, 4.0);
        const double expectR = std::max(static_cast<double>(c.to * 0.5f) * c.sr, 4.0);
        INFO("sr " << c.sr << " to " << c.to << ": L peak " << peak(L) << " expected " << expectL << ", R peak "
                   << peak(R) << " expected " << expectR);
        REQUIRE(std::abs(static_cast<double>(peak(L)) - expectL) <= 1.0);
        REQUIRE(std::abs(static_cast<double>(peak(R)) - expectR) <= 1.0);
    }
}

TEST_CASE("delay time change glides without a click", "[fx]")
{
    const double sr = 48000.0;
    Fx f(Kind::Delay, sr, 256);
    f.p.delay.timeL = f.p.delay.timeR = 0.2f;
    f.p.delay.feedback = 0.0f;
    f.setMix(1.0f);
    auto a = sine(48000, 220.0, sr);
    auto aR = a;
    f.process(a, aR);
    f.p.delay.timeL = f.p.delay.timeR = 0.21f;
    const auto dryB = sine(24000, 220.0, sr, 0.5f, 48000);
    auto b = dryB;
    auto bR = b;
    f.process(b, bR);
    for (size_t i = 0; i < b.size(); ++i)
        b[i] -= dryB[i]; // wet part only
    const float ref = 0.5f * 2.0f * static_cast<float>(std::numbers::pi) * 220.0f / static_cast<float>(sr);
    // A 10 ms jump in delay time would produce a step of order the amplitude; a glide stays small.
    REQUIRE(maxDelta(b, 0, b.size()) < 2.0f * ref);
}

TEST_CASE("delay max feedback stays bounded", "[fx]")
{
    const double sr = 48000.0;
    Fx f(Kind::Delay, sr, 256);
    f.p.delay.feedback = 0.95f;
    f.p.delay.pingpong = true;
    f.p.delay.lowpassHz = 20000.0f;
    f.p.delay.highpassHz = 20.0f;
    f.p.delay.timeL = 0.05f;
    f.p.delay.timeR = 0.07f;
    f.setMix(1.0f);
    auto L = noise(48000, 0.25f, 11), R = noise(48000, 0.25f, 12);
    f.process(L, R);
    float maxAbs = 0.0f;
    bool finite = allFinite(L) && allFinite(R);
    for (size_t i = 0; i < L.size(); ++i)
        maxAbs = std::max({ maxAbs, std::abs(L[i]), std::abs(R[i]) });
    std::vector<float> sL(480000, 0.0f), sR(480000, 0.0f);
    f.process(sL, sR);
    finite = finite && allFinite(sL) && allFinite(sR);
    for (size_t i = 0; i < sL.size(); ++i)
        maxAbs = std::max({ maxAbs, std::abs(sL[i]), std::abs(sR[i]) });
    INFO("max |y| " << maxAbs);
    REQUIRE(finite);
    REQUIRE(maxAbs < 4.0f);
}

TEST_CASE("delay feedback repeats and ping-pong alternates channels", "[fx]")
{
    const double sr = 48000.0;
    Fx f(Kind::Delay, sr, 256);
    f.p.delay.timeL = f.p.delay.timeR = 0.1f;
    f.p.delay.feedback = 0.5f;
    f.p.delay.pingpong = true;
    f.p.delay.lowpassHz = 20000.0f;
    f.p.delay.highpassHz = 20.0f;
    f.setMix(1.0f);
    std::vector<float> L(48000, 0.0f), R(48000, 0.0f);
    L[0] = 1.0f; // input on the left only
    f.process(L, R);
    // First echo at 100 ms is on the left, the second (200 ms) has crossed to the right.
    REQUIRE(std::abs(L[4800]) > 0.2f);
    REQUIRE(std::abs(R[4800]) < 0.05f);
    REQUIRE(std::abs(R[9600]) > 0.1f);
    REQUIRE(std::abs(L[9600]) < 0.05f);
}

TEST_CASE("ducking lowers wet while playing", "[fx]")
{
    const double sr = 48000.0;
    auto wetRms = [&](float duck)
    {
        Fx f(Kind::Delay, sr, 256);
        f.p.delay.timeL = f.p.delay.timeR = 0.05f;
        f.p.delay.feedback = 0.0f;
        f.p.delay.duck = duck;
        f.setMix(1.0f);
        std::vector<float> L(48000, 0.5f), R(48000, 0.5f);
        f.process(L, R);
        for (auto& v : L)
            v -= 0.5f; // wet part only (dry is the constant input)
        return rms(L, 24000, 48000);
    };
    const double r0 = wetRms(0.0f), r1 = wetRms(1.0f);
    const double db = 20.0 * std::log10(std::max(r1, 1.0e-12) / r0);
    INFO("duck 0 rms " << r0 << ", duck 1 rms " << r1 << ", " << db << " dB");
    REQUIRE(r0 > 0.4);
    REQUIRE(db < -12.0);

    // The played (dry) signal is never ducked: full duck at mix 1 still passes it at unity.
    Fx f(Kind::Delay, sr, 256);
    f.p.delay.duck = 1.0f;
    f.setMix(1.0f);
    std::vector<float> L(48000, 0.5f), R(48000, 0.5f);
    f.process(L, R);
    REQUIRE(std::abs(L.back() - 0.5f) < 1.0e-3f);
}

TEST_CASE("chorus is a modulated delay of 7 to 15 ms with opposite channel phases", "[fx]")
{
    const double sr = 48000.0;
    Fx f(Kind::Chorus, sr, 256);
    f.p.chorus.depth = 1.0f;
    f.p.chorus.rateHz = 1.0f;
    f.setMix(1.0f);
    std::vector<float> L(48000, 0.0f), R(48000, 0.0f);
    for (size_t i = 1000; i < L.size() - 2000; i += 2000) // one impulse per 2000 samples
        L[i] = R[i] = 1.0f;
    f.process(L, R);
    std::vector<double> dl, dr;
    for (size_t i = 1000; i < L.size() - 2000; i += 2000)
    {
        auto peakAfter = [&](const std::vector<float>& x)
        {
            size_t pk = i;
            for (size_t k = i; k < i + 1000; ++k)
                if (std::abs(x[k]) > std::abs(x[pk]))
                    pk = k;
            return static_cast<double>(pk - i) / sr * 1000.0; // ms
        };
        dl.push_back(peakAfter(L));
        dr.push_back(peakAfter(R));
    }
    double minL = 1e9, maxL = 0, minR = 1e9, maxR = 0;
    for (double v : dl) { minL = std::min(minL, v); maxL = std::max(maxL, v); }
    for (double v : dr) { minR = std::min(minR, v); maxR = std::max(maxR, v); }
    INFO("L " << minL << ".." << maxL << " ms, R " << minR << ".." << maxR << " ms");
    REQUIRE(minL >= 6.5);
    REQUIRE(maxL <= 15.5);
    REQUIRE(minR >= 6.5);
    REQUIRE(maxR <= 15.5);
    REQUIRE(maxL - minL > 3.0); // actually modulating
    REQUIRE(maxR - minR > 3.0);
    int opposite = 0; // L longer than the centre while R is shorter, and vice versa
    for (size_t i = 0; i < dl.size(); ++i)
        if ((dl[i] - 11.0) * (dr[i] - 11.0) <= 0.0)
            ++opposite;
    REQUIRE(opposite >= static_cast<int>(dl.size()) - 3);
}

TEST_CASE("chorus four mode differs from two mode and stays bounded", "[fx]")
{
    const double sr = 48000.0;
    auto run = [&](ChorusMode m)
    {
        Fx f(Kind::Chorus, sr, 256);
        f.p.chorus.mode = m;
        f.p.chorus.depth = 1.0f;
        f.setMix(1.0f);
        auto L = noise(48000, 0.5f, 5);
        auto R = L;
        f.process(L, R);
        return L;
    };
    const auto two = run(ChorusMode::Two), four = run(ChorusMode::Four);
    REQUIRE(allFinite(two));
    REQUIRE(allFinite(four));
    double diff = 0.0;
    for (size_t i = 0; i < two.size(); ++i)
        diff += std::abs(two[i] - four[i]);
    REQUIRE(diff / static_cast<double>(two.size()) > 0.01);
    for (float v : four)
        REQUIRE(std::abs(v) <= 0.65f); // two-tap average; cubic interpolation overshoots a little
}

TEST_CASE("reverb rt60 tracks decay", "[fx]")
{
    const double sr = 48000.0;
    for (float decay : { 1.0f, 2.0f, 4.0f })
    {
        Fx f(Kind::Reverb, sr, 256);
        f.p.reverb.decay = decay;
        f.p.reverb.size = 0.8f;
        f.p.reverb.predelay = 0.0f;
        f.setMix(1.0f);
        const int n = static_cast<int>(sr * (decay * 2.0f + 2.0f));
        std::vector<float> L(static_cast<size_t>(n), 0.0f), R(static_cast<size_t>(n), 0.0f);
        L[0] = R[0] = 1.0f;
        f.process(L, R);
        REQUIRE(allFinite(L));
        L[0] -= 1.0f; // remove the dry impulse: wet only
        R[0] -= 1.0f;

        // Schroeder backward integration of the energy.
        std::vector<double> edc(L.size());
        double acc = 0.0;
        for (size_t i = L.size(); i-- > 0;)
        {
            acc += static_cast<double>(L[i]) * L[i] + static_cast<double>(R[i]) * R[i];
            edc[i] = acc;
        }
        size_t at = 0;
        for (size_t i = 0; i < edc.size(); ++i)
            if (10.0 * std::log10(edc[i] / edc[0] + 1e-30) < -60.0)
            {
                at = i;
                break;
            }
        const double t60 = static_cast<double>(at) / sr;
        INFO("decay " << decay << " measured RT60 " << t60);
        REQUIRE(at > 0);
        REQUIRE(t60 > decay * 0.7);
        REQUIRE(t60 < decay * 1.4);
    }
}

TEST_CASE("reverb tail is dense and decorrelated between channels", "[fx]")
{
    const double sr = 48000.0;
    Fx f(Kind::Reverb, sr, 256);
    f.p.reverb.decay = 3.0f;
    f.setMix(1.0f);
    std::vector<float> L(48000, 0.0f), R(48000, 0.0f);
    L[0] = R[0] = 1.0f;
    f.process(L, R);
    double corr = 0.0, el = 0.0, er = 0.0;
    for (size_t i = 4800; i < 40000; ++i)
    {
        corr += static_cast<double>(L[i]) * R[i];
        el += static_cast<double>(L[i]) * L[i];
        er += static_cast<double>(R[i]) * R[i];
    }
    REQUIRE(el > 1.0e-4);
    const double c = corr / std::sqrt(el * er);
    INFO("L/R correlation " << c);
    REQUIRE(std::abs(c) < 0.5);
}

TEST_CASE("reverb size and predelay changes are click free", "[fx]")
{
    const double sr = 48000.0;
    Fx f(Kind::Reverb, sr, 256);
    f.setMix(1.0f);
    f.p.reverb.decay = 4.0f;
    auto a = sine(48000, 220.0, sr);
    auto aR = a;
    f.process(a, aR);
    const float levelBefore = static_cast<float>(rms(a, 36000, 48000));
    f.p.reverb.size = 0.1f;
    f.p.reverb.predelay = 0.15f;
    auto b = sine(48000, 220.0, sr, 0.5f, 48000);
    auto bR = b;
    f.process(b, bR);
    REQUIRE(allFinite(b));
    REQUIRE(maxDelta(b, 0, b.size()) < 3.0f * std::max(levelBefore, 0.1f));
}

TEST_CASE("fx chain finite at 192k", "[fx]")
{
    const double sr = 192000.0;
    Chorus c;
    StereoDelay d;
    FdnReverb r;
    fx::EnvelopeFollower env;
    c.prepare(sr, 512);
    d.prepare(sr, 512);
    r.prepare(sr, 512);
    env.prepare(sr);

    FxParams p;
    p.chorus = { true, ChorusMode::Four, 5.0f, 1.0f, 1.0f };
    p.delay.on = true;
    p.delay.sync = false;
    p.delay.timeL = 2.0f;
    p.delay.timeR = 1.9f;
    p.delay.feedback = 0.95f;
    p.delay.pingpong = true;
    p.delay.lowpassHz = 20000.0f;
    p.delay.highpassHz = 20.0f;
    p.delay.duck = 1.0f;
    p.delay.mix = 1.0f;
    p.reverb = { true, 1.0f, 20.0f, 0.2f, 0.0f, 1.0f, 1.0f };

    auto L = noise(192000 * 3, 0.9f, 3), R = noise(192000 * 3, 0.9f, 4);
    bool finite = true;
    float maxAbs = 0.0f;
    for (size_t pos = 0; pos < L.size(); pos += 32)
    {
        const int m = static_cast<int>(std::min<size_t>(32, L.size() - pos));
        float* l = L.data() + pos;
        float* rr = R.data() + pos;
        const float e = env.process(l, rr, m);
        c.process(l, rr, m, p.chorus, 0.0f);
        d.process(l, rr, m, p.delay, 0.0f, e);
        r.process(l, rr, m, p.reverb, 0.0f);
        for (int i = 0; i < m; ++i)
        {
            finite = finite && isFiniteBits(l[i]) && isFiniteBits(rr[i]);
            maxAbs = std::max({ maxAbs, std::abs(l[i]), std::abs(rr[i]) });
        }
    }
    INFO("max |y| " << maxAbs);
    REQUIRE(finite);
    REQUIRE(maxAbs < 50.0f);
}

TEST_CASE("fx handle odd block sizes including 1", "[fx]")
{
    const double sr = 48000.0;
    for (Kind k : { Kind::Chorus, Kind::Delay, Kind::Reverb })
    {
        Fx a(k, sr, 256), b(k, sr, 256);
        a.setMix(0.5f);
        b.setMix(0.5f);
        a.p.delay.timeL = b.p.delay.timeL = 0.01f;
        auto inL = noise(5000, 0.5f, 7);
        auto L1 = inL, R1 = inL, L2 = inL, R2 = inL;
        a.process(L1, R1, 1);
        b.process(L2, R2, 1037);
        float err = 0.0f;
        for (size_t i = 0; i < L1.size(); ++i)
            err = std::max(err, std::abs(L1[i] - L2[i]));
        INFO("kind " << static_cast<int>(k) << " err " << err);
        REQUIRE(allFinite(L1));
        REQUIRE(err < 1.0e-3f);
    }
}

// ---- Engine-level: the FX chain is wired into the real engine path -----------------------

namespace
{
struct EngineRig
{
    test::TestProcessor proc;
    ParamSnapshot snap { proc.apvts };
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    HostTransport transport { false, 120.0, 0.0 };

    EngineRig()
    {
        set(pid::chorusOn, 0.0f);
        set(pid::delayOn, 0.0f);
        set(pid::reverbOn, 0.0f);
        set(pid::osc1Wave, static_cast<float>(Waveform::Sine));
        set(pid::mixBalance, 0.0f);
        set(pid::fltCutoff, 20000.0f);
        set(pid::fltEnvAmt, 0.0f);
        set(pid::fltKeytrack, 0.0f);
        engine->prepare(48000.0, 256);
    }

    void set(const juce::String& id, float value)
    {
        auto* p = proc.apvts.getParameter(id);
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(value));
    }

    std::vector<float> render(int samples, bool noteOn)
    {
        std::vector<float> out;
        juce::AudioBuffer<float> buf(2, 256);
        for (int pos = 0; pos < samples; pos += 256)
        {
            const int n = std::min(256, samples - pos);
            buf.setSize(2, n, false, false, true);
            juce::MidiBuffer midi;
            if (pos == 0 && noteOn)
                midi.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 0);
            snap.read(proc.apvts);
            engine->process(buf, midi, snap, transport);
            for (int i = 0; i < n; ++i)
                out.push_back(buf.getSample(0, i));
        }
        return out;
    }

    void noteOff()
    {
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOff(1, 69), 0);
        snap.read(proc.apvts);
        engine->process(buf, midi, snap, transport);
    }
};
} // namespace

TEST_CASE("engine delay produces a delayed copy of the note", "[fx][engine]")
{
    std::vector<float> dry;
    {
        EngineRig r;
        dry = r.render(24000, true);
    }

    EngineRig r;
    r.set(pid::delayOn, 1.0f);
    r.set(pid::delaySync, 0.0f);
    r.set(pid::delayTimeL, 0.1f);
    r.set(pid::delayTimeR, 0.1f);
    r.set(pid::delayFeedback, 0.0f);
    r.set(pid::delayDuck, 0.0f);
    r.set(pid::delayMix, 1.0f);
    const auto out = r.render(24000, true);

    REQUIRE(rms(dry, 0, 24000) > 0.01);
    REQUIRE(maxAbs(dry) < 0.4f); // dry + echo stays below the limiter threshold
    // out = dry + delayed dry: nothing extra before the first echo, then an exact copy.
    float err = 0.0f;
    for (size_t i = 0; i < out.size(); ++i)
    {
        const float echo = i >= 4800 ? dry[i - 4800] : 0.0f;
        err = std::max(err, std::abs((out[i] - dry[i]) - echo));
    }
    INFO("max error between wet part and delayed dry " << err);
    REQUIRE(err < 1.0e-4f);
}

TEST_CASE("engine delay sync follows the host tempo, else the internal tempo", "[fx][engine]")
{
    std::vector<float> dry;
    {
        EngineRig r;
        dry = r.render(30000, true);
    }

    auto check = [&](bool hostPlaying, double bpm, size_t lag)
    {
        EngineRig r;
        r.transport = { hostPlaying, bpm, 0.0 };
        r.set(pid::tempoInternal, 120.0f);
        r.set(pid::delayOn, 1.0f);
        r.set(pid::delaySync, 1.0f);
        r.set(pid::delayDivL, static_cast<float>(Division::Div1_8));
        r.set(pid::delayDivR, static_cast<float>(Division::Div1_8));
        r.set(pid::delayFeedback, 0.0f);
        r.set(pid::delayMix, 1.0f);
        const auto out = r.render(30000, true);
        float err = 0.0f;
        for (size_t i = 0; i < out.size(); ++i)
        {
            const float echo = i >= lag ? dry[i - lag] : 0.0f;
            err = std::max(err, std::abs((out[i] - dry[i]) - echo));
        }
        INFO("host " << hostPlaying << " bpm " << bpm << " lag " << lag << " err " << err);
        REQUIRE(err < 1.0e-4f);
    };
    check(false, 0.0, 12000);  // no host tempo: internal 120 bpm, 1/8 = 0.25 s
    check(false, 90.0, 16000); // host stopped but at 90 bpm: 1/8 = 1/3 s (final review I3)
    check(true, 60.0, 24000);  // host playing at 60 bpm: 1/8 = 0.5 s
}

TEST_CASE("engine fx chain stays finite with everything on and the reverb rings after note off", "[fx][engine]")
{
    EngineRig r;
    r.set(pid::chorusOn, 1.0f);
    r.set(pid::delayOn, 1.0f);
    r.set(pid::reverbOn, 1.0f);
    r.set(pid::reverbMix, 0.5f);
    r.set(pid::reverbDecay, 6.0f);
    const auto out = r.render(24000, true);
    REQUIRE(allFinite(out));
    REQUIRE(rms(out) > 0.005);
    r.noteOff();
    const auto tail = r.render(24000, false);
    REQUIRE(allFinite(tail));
    // The synth's amp release is short compared with the 6 s reverb: energy remains late on.
    REQUIRE(rms(tail, 12000, 24000) > 1.0e-4);
}

TEST_CASE("DC blocker removes offset, keeps bass, returns to exact silence", "[fx][dc]")
{
    constexpr double sr = 48000.0;
    fx::DcBlocker b;
    b.prepare(sr, 5.0);

    // A 40 Hz sine riding on a 0.3 offset: after settling, the mean is ~0 and the sine keeps its level.
    std::vector<float> x(static_cast<size_t>(sr * 2));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = 0.3f + 0.5f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 40.0 * static_cast<double>(i) / sr));
    for (size_t i = 0; i < x.size(); i += 32)
        b.process(x.data() + i, static_cast<int>(std::min<size_t>(32, x.size() - i)));
    double mean = 0.0, peak = 0.0;
    for (size_t i = x.size() / 2; i < x.size(); ++i) // last second
    {
        mean += x[i];
        peak = std::max(peak, static_cast<double>(std::abs(x[i])));
    }
    mean /= static_cast<double>(x.size() / 2);
    CHECK(std::abs(mean) < 1.0e-3);
    CHECK(std::abs(20.0 * std::log10(peak / 0.5)) < 0.1); // 40 Hz: about -0.07 dB

    // Then silence: the tail decays and becomes exactly zero (no endless exponential tail).
    std::vector<float> z(static_cast<size_t>(sr), 0.0f);
    for (size_t i = 0; i < z.size(); i += 32)
        b.process(z.data() + i, 32);
    CHECK(std::all_of(z.end() - 4800, z.end(), [](float v) { return v == 0.0f; }));
}
