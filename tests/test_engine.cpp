#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

#include "TestProcessor.h"
#include "dsp/Engine.h"
#include "dsp/Limiter.h"
#include "dsp/ParamSnapshot.h"
#include "dsp/Params.h"

using namespace racso;

namespace
{
bool isFiniteBits(float v)
{
    return (std::bit_cast<std::uint32_t>(v) & 0x7f800000u) != 0x7f800000u;
}

// Headless processor + snapshot + engine. Parameters are set through the APVTS like a host would.
struct Rig
{
    test::TestProcessor proc;
    ParamSnapshot snap { proc.apvts };
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    HostTransport transport { false, 120.0, 0.0 };
    double rate = 48000.0;

    void prepare(double sr, int maxBlock)
    {
        rate = sr;
        engine->prepare(sr, maxBlock);
    }

    void set(const juce::String& id, float value)
    {
        auto* p = proc.apvts.getParameter(id);
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(value));
    }

    // Pure 440 Hz-style sine path: osc1 sine only, open filter, no filter envelope.
    void sinePatch()
    {
        set(pid::osc1Wave, static_cast<float>(Waveform::Sine));
        set(pid::mixBalance, 0.0f);
        set(pid::fltCutoff, 20000.0f);
        set(pid::fltRes, 0.0f);
        set(pid::fltEnvAmt, 0.0f);
        set(pid::fltKeytrack, 0.0f);
        set(pid::fltMode, static_cast<float>(FilterMode::LP12));
    }

    // Renders `samples` in blocks of `block`; `midiAt0` events go into the first block at the
    // given sample positions. Appends the left channel to `out` (right to `outR` if given).
    void render(int samples, int block, std::vector<float>& out, const juce::MidiBuffer& midiAt0 = {},
                std::vector<float>* outR = nullptr)
    {
        juce::AudioBuffer<float> buf(2, block);
        bool first = true;
        for (int pos = 0; pos < samples; pos += block)
        {
            const int n = std::min(block, samples - pos);
            buf.setSize(2, n, false, false, true);
            juce::MidiBuffer midi;
            if (first)
                midi = midiAt0;
            first = false;
            snap.read(proc.apvts);
            engine->process(buf, midi, snap, transport);
            for (int i = 0; i < n; ++i)
            {
                out.push_back(buf.getSample(0, i));
                if (outR != nullptr)
                    outR->push_back(buf.getSample(1, i));
            }
        }
    }

    void midi(const juce::MidiMessage& m, int samplePos = 0, int block = 256)
    {
        juce::MidiBuffer mb;
        mb.addEvent(m, samplePos);
        std::vector<float> sink;
        render(block, block, sink, mb);
    }
};

double rms(const std::vector<float>& x, size_t from = 0, size_t to = 0)
{
    if (to == 0 || to > x.size())
        to = x.size();
    double s = 0.0;
    for (size_t i = from; i < to; ++i)
        s += static_cast<double>(x[i]) * x[i];
    return to > from ? std::sqrt(s / static_cast<double>(to - from)) : 0.0;
}

bool allFinite(const std::vector<float>& x)
{
    return std::all_of(x.begin(), x.end(), isFiniteBits);
}

// Frequency from interpolated positive-going zero crossings over [from, end).
double measureHz(const std::vector<float>& x, double sr, size_t from)
{
    double first = -1.0, last = -1.0;
    int count = 0;
    for (size_t i = std::max<size_t>(from, 1); i < x.size(); ++i)
    {
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const double t = static_cast<double>(i - 1) + x[i - 1] / (x[i - 1] - x[i]);
            if (first < 0.0)
                first = t;
            last = t;
            ++count;
        }
    }
    return count > 1 ? (count - 1) * sr / (last - first) : 0.0;
}
} // namespace

TEST_CASE("engine renders note from midi", "[engine]")
{
    Rig r;
    r.prepare(48000.0, 512);
    juce::MidiBuffer mb;
    mb.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 100);
    std::vector<float> L, R;
    r.render(512, 512, L, mb, &R);

    for (int i = 0; i < 100; ++i)
    {
        INFO("sample " << i);
        REQUIRE(L[static_cast<size_t>(i)] == 0.0f);
        REQUIRE(R[static_cast<size_t>(i)] == 0.0f);
    }
    r.render(24000, 512, L, {}, &R);
    const double level = rms(L, 100, 100 + 24000);
    INFO("rms " << level);
    REQUIRE(level > 0.01);
    REQUIRE(allFinite(L));
    REQUIRE(allFinite(R));
}

TEST_CASE("engine handles block size 1 and 1037", "[engine]")
{
    auto run = [](int block)
    {
        Rig r;
        r.prepare(48000.0, block);
        juce::MidiBuffer mb;
        mb.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
        std::vector<float> L;
        L.reserve(48000);
        r.render(48000, block, L, mb);
        return L;
    };

    const auto a = run(1);
    const auto b = run(1037);
    REQUIRE(a.size() == 48000);
    REQUIRE(b.size() == 48000);
    REQUIRE(allFinite(a));
    REQUIRE(allFinite(b));
    const double ra = rms(a), rb = rms(b);
    const double diffDb = 20.0 * std::log10(ra / rb);
    INFO("rms 1: " << ra << " rms 1037: " << rb << " diff dB " << diffDb);
    REQUIRE(ra > 0.01);
    REQUIRE(std::abs(diffDb) < 0.5);
}

TEST_CASE("engine reprepare at new rate keeps tuning", "[engine]")
{
    Rig r;
    r.sinePatch();
    r.prepare(48000.0, 256);
    juce::MidiBuffer mb;
    mb.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 0);
    std::vector<float> L;
    r.render(9600, 256, L, mb);
    REQUIRE(rms(L) > 0.01);

    r.prepare(96000.0, 256); // mid-note
    std::vector<float> after;
    r.render(9600, 256, after);
    REQUIRE(allFinite(after));

    juce::MidiBuffer mb2;
    mb2.addEvent(juce::MidiMessage::noteOff(1, 69), 0);
    mb2.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 1);
    std::vector<float> fresh;
    r.render(48000, 256, fresh, mb2);
    REQUIRE(allFinite(fresh));
    const double hz = measureHz(fresh, 96000.0, 9600);
    INFO("measured " << hz << " Hz");
    REQUIRE(std::abs(hz - 440.0) <= 2.0);
}

TEST_CASE("parameter change is smoothed", "[engine]")
{
    Rig r;
    r.sinePatch();
    r.set(pid::outVolume, -60.0f);
    r.prepare(48000.0, 256);
    juce::MidiBuffer mb;
    mb.addEvent(juce::MidiMessage::noteOn(1, 36, 1.0f), 0);
    std::vector<float> L;
    r.render(12000, 256, L, mb);

    r.set(pid::outVolume, 0.0f); // step between blocks
    r.render(24000, 256, L);

    float peak = 0.0f, maxDelta = 0.0f;
    for (size_t i = 1; i < L.size(); ++i)
    {
        peak = std::max(peak, std::abs(L[i]));
        maxDelta = std::max(maxDelta, std::abs(L[i] - L[i - 1]));
    }
    INFO("peak " << peak << " max delta " << maxDelta);
    REQUIRE(peak > 0.1f);
    REQUIRE(maxDelta < 0.05f * peak);
}

TEST_CASE("engine applies pitch bend range", "[engine]")
{
    Rig r;
    r.sinePatch();
    r.set(pid::voiceBendUp, 12.0f);
    r.set(pid::voiceBendDown, 7.0f);
    r.prepare(48000.0, 256);

    SECTION("full up = +12 st")
    {
        juce::MidiBuffer mb;
        mb.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 0);
        mb.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 0);
        std::vector<float> L;
        r.render(24000, 256, L, mb);
        REQUIRE(std::abs(measureHz(L, 48000.0, 4800) - 880.0) <= 3.0);
    }
    SECTION("full down = -7 st")
    {
        juce::MidiBuffer mb;
        mb.addEvent(juce::MidiMessage::pitchWheel(1, 0), 0);
        mb.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 0);
        std::vector<float> L;
        r.render(24000, 256, L, mb);
        const double expected = 440.0 * std::pow(2.0, -7.0 / 12.0);
        REQUIRE(std::abs(measureHz(L, 48000.0, 4800) - expected) <= 2.0);
    }
}

TEST_CASE("engine master octave transposes and note-off still matches", "[engine]")
{
    Rig r;
    r.sinePatch();
    r.set(pid::masterOctave, 1.0f);
    r.prepare(48000.0, 256);
    juce::MidiBuffer mb;
    mb.addEvent(juce::MidiMessage::noteOn(1, 57, 1.0f), 0);
    std::vector<float> L;
    r.render(24000, 256, L, mb);
    REQUIRE(std::abs(measureHz(L, 48000.0, 4800) - 440.0) <= 2.0);

    r.set(pid::masterOctave, 0.0f); // changing octave while held must not orphan the note
    r.midi(juce::MidiMessage::noteOff(1, 57));
    std::vector<float> tail;
    r.render(48000, 256, tail);
    REQUIRE(rms(tail, 24000) == 0.0);
}

TEST_CASE("engine routes mod matrix with global and per-voice sources", "[engine]")
{
    Rig r;
    r.sinePatch();

    SECTION("mod wheel -> osc1 pitch (global source)")
    {
        r.set(pid::mod(1, "src"), static_cast<float>(ModSrc::ModWheel));
        r.set(pid::mod(1, "dst"), static_cast<float>(ModDst::Osc1Pitch));
        r.set(pid::mod(1, "amt"), 0.5f); // +12 st at full wheel
        r.prepare(48000.0, 256);
        juce::MidiBuffer mb;
        mb.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
        mb.addEvent(juce::MidiMessage::noteOn(1, 69, 0.5f), 0);
        std::vector<float> L;
        r.render(36000, 256, L, mb);
        REQUIRE(std::abs(measureHz(L, 48000.0, 12000) - 880.0) <= 3.0);
    }
    SECTION("velocity -> osc1 pitch (per-voice source)")
    {
        r.set(pid::mod(2, "src"), static_cast<float>(ModSrc::Velocity));
        r.set(pid::mod(2, "dst"), static_cast<float>(ModDst::Osc1Pitch));
        r.set(pid::mod(2, "amt"), 0.5f);
        r.prepare(48000.0, 256);
        juce::MidiBuffer mb;
        mb.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<juce::uint8>(127)), 0);
        std::vector<float> L;
        r.render(36000, 256, L, mb);
        REQUIRE(std::abs(measureHz(L, 48000.0, 12000) - 880.0) <= 3.0);
    }
    SECTION("macro -> osc1 pitch offset")
    {
        r.set(pid::macro(2), 1.0f);
        r.set(pid::macroDst(2, 1), static_cast<float>(ModDst::Osc1Pitch));
        r.set(pid::macroAmt(2, 1), -0.5f); // -12 st
        r.prepare(48000.0, 256);
        juce::MidiBuffer mb;
        mb.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 0);
        std::vector<float> L;
        r.render(36000, 256, L, mb);
        REQUIRE(std::abs(measureHz(L, 48000.0, 12000) - 220.0) <= 2.0);
    }
}

TEST_CASE("engine midi controllers", "[engine]")
{
    Rig r;
    r.set(pid::aenvRelease, 0.05f);
    r.prepare(48000.0, 256);

    SECTION("velocity-0 note-on releases")
    {
        juce::MidiBuffer mb;
        mb.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        mb.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(0)), 128);
        std::vector<float> L;
        r.render(48000, 256, L, mb);
        REQUIRE(rms(L, 0, 2000) > 0.0);
        REQUIRE(rms(L, 24000) == 0.0);
    }
    SECTION("sustain pedal holds, release on pedal up")
    {
        juce::MidiBuffer mb;
        mb.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
        mb.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        mb.addEvent(juce::MidiMessage::noteOff(1, 60), 10);
        std::vector<float> L;
        r.render(24000, 256, L, mb);
        REQUIRE(rms(L, 12000) > 0.01);
        r.midi(juce::MidiMessage::controllerEvent(1, 64, 0));
        std::vector<float> tail;
        r.render(24000, 256, tail);
        REQUIRE(rms(tail, 12000) == 0.0);
    }
    SECTION("all notes off (CC123) and all sound off (CC120)")
    {
        const int cc = GENERATE(120, 123);
        juce::MidiBuffer mb;
        mb.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        mb.addEvent(juce::MidiMessage::noteOn(1, 64, 1.0f), 0);
        std::vector<float> L;
        r.render(4800, 256, L, mb);
        REQUIRE(rms(L) > 0.01);
        r.midi(juce::MidiMessage::controllerEvent(1, cc, 0));
        std::vector<float> tail;
        r.render(24000, 256, tail);
        REQUIRE(rms(tail, 12000) == 0.0);
    }
}

TEST_CASE("engine splits at midi events sample-accurately", "[engine]")
{
    Rig r;
    r.prepare(48000.0, 1024);
    juce::MidiBuffer mb;
    mb.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 777);
    std::vector<float> L;
    r.render(1024, 1024, L, mb);
    for (size_t i = 0; i < 777; ++i)
        REQUIRE(L[i] == 0.0f);
    float after = 0.0f;
    for (size_t i = 777; i < 820; ++i)
        after = std::max(after, std::abs(L[i]));
    REQUIRE(after > 0.0f);
}

TEST_CASE("safety limiter is transparent below -1 dBFS", "[engine]")
{
    SafetyLimiter lim;
    lim.prepare(48000.0);
    const float amp = juce::Decibels::decibelsToGain(-6.0f);
    std::vector<float> l(4800), rr(4800);
    for (size_t i = 0; i < l.size(); ++i)
        l[i] = rr[i] = amp * std::sin(2.0f * std::numbers::pi_v<float> * 1000.0f * static_cast<float>(i) / 48000.0f);
    const auto inL = l;
    lim.process(l.data(), rr.data(), static_cast<int>(l.size()));
    float maxErrDb = 0.0f;
    for (size_t i = 0; i < l.size(); ++i)
        if (std::abs(inL[i]) > 1.0e-3f)
            maxErrDb = std::max(maxErrDb, std::abs(20.0f * std::log10(l[i] / inL[i])));
    REQUIRE(maxErrDb < 0.01f);
}

TEST_CASE("safety limiter holds hot signals below 0 dBFS", "[engine]")
{
    SafetyLimiter lim;
    lim.prepare(48000.0);
    std::vector<float> l(9600), rr(9600);
    for (size_t i = 0; i < l.size(); ++i)
    {
        l[i] = 6.0f * std::sin(2.0f * std::numbers::pi_v<float> * 220.0f * static_cast<float>(i) / 48000.0f);
        rr[i] = -l[i];
    }
    lim.process(l.data(), rr.data(), static_cast<int>(l.size()));
    float peak = 0.0f;
    for (size_t i = 0; i < l.size(); ++i)
        peak = std::max({ peak, std::abs(l[i]), std::abs(rr[i]) });
    REQUIRE(peak < 1.0f);
    REQUIRE(peak > 0.9f);
}

// Final review M3: a non-finite sample reaching the limiter must not turn into NaN (inf * 0) or
// leave the envelope stuck at infinity.
TEST_CASE("safety limiter turns non-finite input into silence and recovers", "[engine]")
{
    SafetyLimiter lim;
    lim.prepare(48000.0);
    std::vector<float> l(4800, 0.25f), rr(4800, 0.25f);
    l[10] = std::numeric_limits<float>::infinity();
    rr[11] = -std::numeric_limits<float>::infinity();
    l[12] = std::numeric_limits<float>::quiet_NaN();
    lim.process(l.data(), rr.data(), static_cast<int>(l.size()));
    CHECK(allFinite(l));
    CHECK(allFinite(rr));
    CHECK(l[10] == 0.0f);
    CHECK(l[100] == 0.25f); // the envelope was not pushed up: quiet samples still pass bit-exact
    CHECK(rr[4799] == 0.25f);
}

// Final review M1: 7-bit controllers (mod wheel, aftertouch, expression) are smoothed (~5 ms) before
// they reach the mod matrix, so a CC step becomes a short ramp instead of a zipper step.
TEST_CASE("mod wheel steps are smoothed before the mod matrix", "[engine]")
{
    const int cc = GENERATE(1, 11, -1); // -1: channel aftertouch
    Rig r;
    const auto src = cc == 1 ? ModSrc::ModWheel : cc == 11 ? ModSrc::Expression : ModSrc::Aftertouch;
    r.set(pid::mod(1, "src"), static_cast<float>(src));
    r.set(pid::mod(1, "dst"), static_cast<float>(ModDst::DelayMix));
    r.set(pid::mod(1, "amt"), 1.0f);
    r.prepare(48000.0, 32);

    std::vector<float> sink;
    r.render(256, 32, sink); // settle at 0
    REQUIRE(r.engine->globalMod().delayMix == 0.0f);

    juce::MidiBuffer step;
    step.addEvent(cc < 0 ? juce::MidiMessage::channelPressureChange(1, 127) : juce::MidiMessage::controllerEvent(1, cc, 127), 0);
    std::vector<float> values;
    r.render(32, 32, sink, step);
    values.push_back(r.engine->globalMod().delayMix);
    for (int b = 0; b < 200; ++b)
    {
        r.render(32, 32, sink);
        values.push_back(r.engine->globalMod().delayMix);
    }
    const float full = values.back();
    INFO("first " << values[0] << " full " << full);
    REQUIRE(full > 0.0f);
    CHECK(values[0] < 0.5f * full); // not a step
    for (size_t i = 1; i < values.size(); ++i)
        CHECK(values[i] >= values[i - 1]); // a monotonic ramp
    // ~5 ms: within 1 % of the target after 25 ms (37 sub-blocks of 32 samples).
    CHECK(values[37] > 0.99f * full);
}
