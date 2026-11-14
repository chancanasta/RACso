#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include "dsp/Choices.h"
#include "dsp/Envelope.h"

using namespace racso;

namespace
{
constexpr double kRate = 48000.0;

int samples(double seconds) { return static_cast<int>(seconds * kRate); }

EnvParams params(float delay, float attack, float decay, float sustain, float release)
{
    EnvParams p;
    p.delay = delay;
    p.attack = attack;
    p.decay = decay;
    p.sustain = sustain;
    p.release = release;
    return p;
}
} // namespace

TEST_CASE("attack reaches peak in stated time", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    const EnvParams p = params(0.0f, 0.1f, 1.0f, 1.0f, 0.1f);
    env.noteOn();
    int first = -1;
    for (int i = 0; i < samples(0.3); ++i)
        if (env.process(p) >= 0.99f)
        {
            first = i;
            break;
        }
    REQUIRE(first >= 0);
    const double t = first / kRate;
    CHECK(t >= 0.09);
    CHECK(t <= 0.11);
}

TEST_CASE("decay settles to sustain", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    const EnvParams p = params(0.0f, 0.001f, 0.2f, 0.5f, 0.2f);
    env.noteOn();
    float v = 0.0f;
    for (int i = 0; i < samples(0.25); ++i)
        v = env.process(p);
    CHECK(v >= 0.49f);
    CHECK(v <= 0.52f);
    CHECK(env.stage() == Envelope::Sustain);
}

TEST_CASE("release ends idle", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    const EnvParams p = params(0.0f, 0.001f, 0.01f, 0.8f, 0.3f);
    env.noteOn();
    for (int i = 0; i < samples(0.1); ++i)
        env.process(p);
    REQUIRE(env.active());
    env.noteOff();
    float prev = env.level();
    for (int i = 0; i < samples(0.4); ++i)
    {
        const float v = env.process(p);
        CHECK(v <= prev + 1.0e-6f); // monotonic fall
        prev = v;
    }
    CHECK_FALSE(env.active());
    CHECK(env.process(p) == 0.0f);
}

TEST_CASE("release is not over before the stated time", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    const EnvParams p = params(0.0f, 0.001f, 0.01f, 1.0f, 0.3f);
    env.noteOn();
    for (int i = 0; i < samples(0.1); ++i)
        env.process(p);
    env.noteOff();
    for (int i = 0; i < samples(0.25); ++i)
        env.process(p);
    CHECK(env.active());
}

TEST_CASE("delay stage holds zero", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    const EnvParams p = params(0.05f, 0.01f, 0.1f, 0.5f, 0.1f);
    env.noteOn();
    for (int i = 0; i < samples(0.049); ++i)
        REQUIRE(env.process(p) == 0.0f);
    float v = 0.0f;
    for (int i = 0; i < samples(0.03); ++i)
        v = env.process(p);
    CHECK(v > 0.0f);
}

TEST_CASE("repeat retriggers", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    EnvParams p = params(0.0f, 0.01f, 0.05f, 0.0f, 0.1f);
    p.repeat = true;
    p.repeatHz = 4.0f;
    env.noteOn();
    int crossings = 0;
    bool above = false;
    for (int i = 0; i < samples(1.0); ++i)
    {
        const bool a = env.process(p) > 0.9f;
        if (a && !above)
            ++crossings;
        above = a;
    }
    CHECK(crossings >= 3);
    CHECK(crossings <= 5);
}

TEST_CASE("repeat restarts attack from the current level", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    EnvParams p = params(0.0f, 0.01f, 5.0f, 0.0f, 0.1f); // very slow decay, fast repeat
    p.repeat = true;
    p.repeatHz = 10.0f;
    env.noteOn();
    float prev = 0.0f, maxStep = 0.0f;
    for (int i = 0; i < samples(1.0); ++i)
    {
        const float v = env.process(p);
        if (i > 0)
            maxStep = std::max(maxStep, std::abs(v - prev));
        prev = v;
    }
    CHECK(maxStep < 0.01f); // never jumps to 0 or 1
}

TEST_CASE("repeat off ends at sustain", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    const EnvParams p = params(0.0f, 0.01f, 0.05f, 0.3f, 0.1f);
    env.noteOn();
    float v = 0.0f;
    for (int i = 0; i < samples(1.0); ++i)
        v = env.process(p);
    CHECK(v == 0.3f);
}

TEST_CASE("zero sustain stays active until noteOff", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    const EnvParams p = params(0.0f, 0.001f, 0.05f, 0.0f, 0.05f);
    env.noteOn();
    for (int i = 0; i < samples(0.5); ++i)
        env.process(p);
    CHECK(env.active());
    CHECK(env.level() == 0.0f);
    env.noteOff();
    for (int i = 0; i < samples(0.06); ++i)
        env.process(p);
    CHECK_FALSE(env.active());
}

TEST_CASE("retrigger while releasing restarts from current level", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    const EnvParams p = params(0.2f, 0.05f, 0.1f, 0.8f, 0.5f);
    env.noteOn();
    for (int i = 0; i < samples(0.4); ++i)
        env.process(p);
    env.noteOff();
    for (int i = 0; i < samples(0.1); ++i)
        env.process(p);
    const float before = env.level();
    REQUIRE(before > 0.1f);
    env.noteOn();
    CHECK(env.stage() == Envelope::Attack); // delay is skipped when retriggering
    const float next = env.process(p);
    CHECK(next >= before);
    CHECK(next - before < 0.05f); // no jump
    float v = next;
    for (int i = 0; i < samples(0.5); ++i)
        v = env.process(p);
    CHECK(v == 0.8f);
}

TEST_CASE("velocity scales attack and release times", "[envelope]")
{
    EnvParams slow = params(0.0f, 0.05f, 1.0f, 1.0f, 0.1f);
    slow.velAttackScale = 2.0f;
    EnvParams normal = slow;
    normal.velAttackScale = 1.0f;

    auto timeToPeak = [&](const EnvParams& p)
    {
        Envelope env;
        env.prepare(kRate);
        env.noteOn();
        for (int i = 0; i < samples(1.0); ++i)
            if (env.process(p) >= 0.99f)
                return i / kRate;
        return -1.0;
    };
    const double ratio = timeToPeak(slow) / timeToPeak(normal);
    CHECK(ratio > 1.9);
    CHECK(ratio < 2.1);

    auto timeToIdle = [&](float scale)
    {
        EnvParams p = params(0.0f, 0.001f, 0.01f, 1.0f, 0.1f);
        p.velReleaseScale = scale;
        Envelope env;
        env.prepare(kRate);
        env.noteOn();
        for (int i = 0; i < samples(0.05); ++i)
            env.process(p);
        env.noteOff();
        int n = 0;
        while (env.active() && n < samples(2.0))
        {
            env.process(p);
            ++n;
        }
        return n / kRate;
    };
    const double r = timeToIdle(3.0) / timeToIdle(1.0);
    CHECK(r > 2.8);
    CHECK(r < 3.2);
}

TEST_CASE("fastRelease fades within time", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    const EnvParams p = params(0.0f, 0.001f, 0.01f, 1.0f, 2.0f);
    env.noteOn();
    for (int i = 0; i < samples(0.1); ++i)
        env.process(p);
    REQUIRE(env.level() == 1.0f);
    env.fastRelease(0.003f);
    int n = 0;
    while (env.active() && n < samples(0.05))
    {
        env.process(p);
        ++n;
    }
    CHECK_FALSE(env.active());
    CHECK(n <= samples(0.005));
}

TEST_CASE("fastRelease while idle is a no-op", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    env.fastRelease(0.003f);
    CHECK_FALSE(env.active());
}

TEST_CASE("mod envelope AD ignores note off", "[envelope]")
{
    ModEnvelope env;
    env.prepare(kRate);
    env.noteOn();
    env.noteOff(); // ignored in AD
    float peak = 0.0f;
    for (int i = 0; i < samples(0.2); ++i)
        peak = std::max(peak, env.process(0.01f, 0.05f, ModEnvMode::AD));
    CHECK(peak == 1.0f);
    for (int i = 0; i < samples(0.2); ++i)
        env.process(0.01f, 0.05f, ModEnvMode::AD);
    CHECK_FALSE(env.active());
    CHECK(env.process(0.01f, 0.05f, ModEnvMode::AD) == 0.0f);
}

TEST_CASE("mod envelope AR holds until note off", "[envelope]")
{
    ModEnvelope env;
    env.prepare(kRate);
    env.noteOn();
    float v = 0.0f;
    for (int i = 0; i < samples(1.0); ++i)
        v = env.process(0.01f, 0.05f, ModEnvMode::AR);
    CHECK(v == 1.0f);
    CHECK(env.active());
    env.noteOff();
    for (int i = 0; i < samples(0.1); ++i)
        v = env.process(0.01f, 0.05f, ModEnvMode::AR);
    CHECK(v == 0.0f);
    CHECK_FALSE(env.active());
}

TEST_CASE("long decay and release complete at high sample rates", "[envelope]")
{
    // Per-sample steps near the end of a long segment fall below float precision at 192 kHz.
    for (const double rate : {96000.0, 192000.0})
    {
        for (const float sustain : {0.0f, 0.5f, 0.9f})
        {
            INFO("rate " << rate << " sustain " << sustain);
            Envelope env;
            env.prepare(rate);
            const EnvParams p = params(0.0f, 0.001f, 20.0f, sustain, 20.0f);
            env.noteOn();
            const int64_t n = static_cast<int64_t>(rate * 21.0); // stated 20 s plus margin
            for (int64_t i = 0; i < n; ++i)
                env.process(p);
            CHECK(env.stage() == Envelope::Sustain);
            CHECK(env.level() == sustain);

            env.noteOff();
            for (int64_t i = 0; i < n; ++i)
                env.process(p);
            CHECK_FALSE(env.active());
        }
    }
}

TEST_CASE("retrigger of an active envelope at zero level skips delay", "[envelope]")
{
    Envelope env;
    env.prepare(kRate);
    const EnvParams p = params(0.5f, 0.2f, 0.05f, 0.0f, 0.3f);

    // Sustain stage with sustain = 0: active, level 0.
    env.noteOn();
    for (int i = 0; i < samples(0.5 + 0.2 + 0.5); ++i)
        env.process(p);
    REQUIRE(env.stage() == Envelope::Sustain);
    REQUIRE(env.level() == 0.0f);
    env.noteOn();
    CHECK(env.stage() == Envelope::Attack);
    env.process(p);
    CHECK(env.level() > 0.0f); // rising immediately, not held at 0 for the delay

    // Early in a long attack (level still tiny).
    Envelope env2;
    env2.prepare(kRate);
    env2.noteOn();
    for (int i = 0; i < samples(0.5) + 5; ++i)
        env2.process(p);
    REQUIRE(env2.stage() == Envelope::Attack);
    env2.noteOn();
    CHECK(env2.stage() == Envelope::Attack);

    // Retrigger during Delay restarts the delay rather than skipping it.
    Envelope env3;
    env3.prepare(kRate);
    env3.noteOn();
    env3.process(p);
    env3.noteOn();
    CHECK(env3.stage() == Envelope::Delay);
}

TEST_CASE("mod envelope gate does not depend on process ordering", "[envelope]")
{
    ModEnvelope env;
    env.prepare(kRate);
    // noteOn and noteOff before any process() call with AR mode.
    env.noteOn();
    env.noteOff();
    float peak = 0.0f;
    for (int i = 0; i < samples(0.5); ++i)
        peak = std::max(peak, env.process(0.01f, 0.05f, ModEnvMode::AR));
    CHECK_FALSE(env.active()); // released: must not stick at 1.0
    CHECK(env.level() == 0.0f);
    CHECK(peak < 1.0f);

    // Same for a note held across a switch into AR on the first process call.
    ModEnvelope env2;
    env2.prepare(kRate);
    env2.noteOn();
    float v = 0.0f;
    for (int i = 0; i < samples(0.5); ++i)
        v = env2.process(0.01f, 0.05f, ModEnvMode::AR);
    CHECK(v == 1.0f);
    env2.noteOff();
    for (int i = 0; i < samples(0.5); ++i)
        env2.process(0.01f, 0.05f, ModEnvMode::AR);
    CHECK_FALSE(env2.active());
}
