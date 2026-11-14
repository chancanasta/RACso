#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <set>

#include "dsp/Choices.h"
#include "dsp/Lfo.h"

using namespace racso;

namespace
{
constexpr double kRate = 48000.0;
int samples(double seconds) { return static_cast<int>(seconds * kRate); }
} // namespace

TEST_CASE("lfo rate accurate", "[lfo]")
{
    Lfo lfo;
    lfo.prepare(kRate);
    lfo.reset(1);
    int crossings = 0;
    float prev = 0.0f;
    for (int i = 0; i < samples(2.0); ++i)
    {
        const float v = lfo.process(5.0f, LfoWave::Sine, 0.0f);
        if (prev <= 0.0f && v > 0.0f)
            ++crossings;
        prev = v;
    }
    CHECK(crossings >= 9);
    CHECK(crossings <= 11);
}

TEST_CASE("lfo outputs bounded", "[lfo]")
{
    for (int w = 0; w < static_cast<int>(LfoWave::Count); ++w)
    {
        Lfo lfo;
        lfo.prepare(kRate);
        lfo.reset(1234u + static_cast<uint32_t>(w));
        float lo = 1.0f, hi = -1.0f;
        for (int i = 0; i < samples(10.0); ++i)
        {
            const float v = lfo.process(7.3f, static_cast<LfoWave>(w), 0.0f);
            REQUIRE(v >= -1.0f);
            REQUIRE(v <= 1.0f);
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        INFO("wave " << w);
        CHECK(hi > 0.5f); // actually moves, not just clamped silence
        CHECK(lo < -0.5f);
    }
}

TEST_CASE("fade ramps amplitude", "[lfo]")
{
    Lfo lfo;
    lfo.prepare(kRate);
    lfo.reset(1);
    lfo.noteOn();
    float earlyPeak = 0.0f, latePeak = 0.0f;
    for (int i = 0; i < samples(1.0); ++i)
    {
        const float v = std::abs(lfo.process(5.0f, LfoWave::Sine, 1.0f));
        const double t = i / kRate;
        if (t < 0.1)
            earlyPeak = std::max(earlyPeak, v);
        if (t >= 0.9)
            latePeak = std::max(latePeak, v);
    }
    CHECK(earlyPeak < 0.15f);
    CHECK(latePeak > 0.85f);
}

TEST_CASE("noteOn restarts the fade", "[lfo]")
{
    Lfo lfo;
    lfo.prepare(kRate);
    lfo.reset(1);
    for (int i = 0; i < samples(0.5); ++i)
        lfo.process(5.0f, LfoWave::Sine, 0.1f); // fade long finished
    lfo.noteOn(false);
    float peak = 0.0f;
    for (int i = 0; i < samples(0.01); ++i)
        peak = std::max(peak, std::abs(lfo.process(5.0f, LfoWave::Sine, 0.1f)));
    CHECK(peak < 0.1f);
}

TEST_CASE("noteOn resets phase only when asked", "[lfo]")
{
    Lfo a, b;
    a.prepare(kRate);
    b.prepare(kRate);
    a.reset(1);
    b.reset(1);
    for (int i = 0; i < 1000; ++i)
    {
        a.process(5.0f, LfoWave::SawUp, 0.0f);
        b.process(5.0f, LfoWave::SawUp, 0.0f);
    }
    a.noteOn(true);
    b.noteOn(false);
    CHECK(a.process(5.0f, LfoWave::SawUp, 0.0f) == -1.0f); // phase 0
    CHECK(b.process(5.0f, LfoWave::SawUp, 0.0f) > -0.8f);  // kept running
}

TEST_CASE("sample hold steps", "[lfo]")
{
    Lfo lfo;
    lfo.prepare(kRate);
    lfo.reset(99);
    std::set<float> values;
    for (int i = 0; i < samples(1.0); ++i)
        values.insert(lfo.process(10.0f, LfoWave::SampleHold, 0.0f));
    CHECK(values.size() <= 11);
    CHECK(values.size() >= 8);
}

TEST_CASE("smooth random is continuous", "[lfo]")
{
    Lfo lfo;
    lfo.prepare(kRate);
    lfo.reset(7);
    float prev = lfo.process(10.0f, LfoWave::SmoothRandom, 0.0f);
    float maxStep = 0.0f;
    for (int i = 0; i < samples(2.0); ++i)
    {
        const float v = lfo.process(10.0f, LfoWave::SmoothRandom, 0.0f);
        maxStep = std::max(maxStep, std::abs(v - prev));
        prev = v;
    }
    CHECK(maxStep < 0.01f);
}

TEST_CASE("same seed gives same random sequence", "[lfo]")
{
    Lfo a, b;
    a.prepare(kRate);
    b.prepare(kRate);
    a.reset(42);
    b.reset(42);
    for (int i = 0; i < samples(0.5); ++i)
        REQUIRE(a.process(10.0f, LfoWave::SampleHold, 0.0f) == b.process(10.0f, LfoWave::SampleHold, 0.0f));
}
