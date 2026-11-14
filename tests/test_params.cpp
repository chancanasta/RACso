#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <set>
#include <string>

#include "TestProcessor.h"
#include "dsp/Choices.h"
#include "dsp/Params.h"
#include "dsp/Tempo.h"

using Catch::Matchers::WithinAbs;

namespace
{
float denormalisedDefault(racso::test::TestProcessor& p, const juce::String& id)
{
    auto* param = p.apvts.getParameter(id);
    REQUIRE(param != nullptr);
    return param->convertFrom0to1(param->getDefaultValue());
}
} // namespace

TEST_CASE("all parameter ids are unique")
{
    racso::test::TestProcessor proc;
    const auto& params = proc.getParameters();

    std::set<std::string> ids;
    for (auto* p : params)
        ids.insert(static_cast<juce::AudioProcessorParameterWithID*>(p)->getParameterID().toStdString());

    REQUIRE(ids.size() == static_cast<size_t>(params.size()));
}

TEST_CASE("parameter count matches table")
{
    racso::test::TestProcessor proc;
    REQUIRE(proc.getParameters().size() == racso::kParameterCount);
    REQUIRE(racso::kParameterCount == 170);
}

TEST_CASE("defaults match spec values")
{
    racso::test::TestProcessor proc;

    CHECK_THAT(denormalisedDefault(proc, racso::pid::fltCutoff), WithinAbs(6000.0, 1.0));
    CHECK(denormalisedDefault(proc, racso::pid::voicePoly) == 8.0f);
    CHECK(denormalisedDefault(proc, racso::pid::osc2Wave) == static_cast<float>(racso::Waveform::Pulse));
    CHECK_THAT(denormalisedDefault(proc, racso::pid::outVolume), WithinAbs(-6.0, 1.0e-4));
    CHECK(denormalisedDefault(proc, racso::pid::delayDivL) == static_cast<float>(racso::Division::Div1_8D));
    CHECK_THAT(denormalisedDefault(proc, racso::pid::osc2Fine), WithinAbs(7.0, 1.0e-4));
}

TEST_CASE("ranges follow the table")
{
    racso::test::TestProcessor proc;
    auto range = [&](const juce::String& id) { return proc.apvts.getParameter(id)->getNormalisableRange(); };

    CHECK_THAT(range(racso::pid::fltCutoff).start, WithinAbs(20.0, 1e-4));
    CHECK_THAT(range(racso::pid::fltCutoff).end, WithinAbs(20000.0, 1e-2));
    // centre skew: normalised 0.5 maps to 1000 Hz
    CHECK_THAT(proc.apvts.getParameter(racso::pid::fltCutoff)->convertFrom0to1(0.5f), WithinAbs(1000.0, 1.0));
    CHECK_THAT(range(racso::pid::voicePoly).end, WithinAbs(16.0, 1e-4));
    CHECK_THAT(range(racso::pid::masterOctave).start, WithinAbs(-2.0, 1e-4));
    CHECK_THAT(range(racso::pid::osc1Pw).start, WithinAbs(0.05, 1e-4));
    CHECK_THAT(range(racso::pid::osc1Pw).end, WithinAbs(0.95, 1e-4));
    CHECK_THAT(range(racso::pid::outVolume).start, WithinAbs(-60.0, 1e-4));
    CHECK_THAT(range(racso::pid::delayFeedback).end, WithinAbs(0.95, 1e-4));
}

TEST_CASE("choice parameters carry enum-ordered names")
{
    racso::test::TestProcessor proc;
    auto choices = [&](const juce::String& id) {
        return static_cast<juce::AudioParameterChoice*>(proc.apvts.getParameter(id))->choices;
    };

    CHECK(choices(racso::pid::osc1Wave).size() == 12);
    CHECK(choices(racso::pid::osc1Wave)[static_cast<int>(racso::Waveform::Custom8)] == "Custom 8");
    CHECK(choices(racso::pid::fltMode).size() == 5);
    CHECK(choices(racso::pid::fltLfoSrc) == juce::StringArray { "LFO 1", "LFO 2" });
    CHECK(choices(racso::pid::fenvRepeatDiv).size() == 19);
    CHECK(choices(racso::pid::mod(1, "src")).size() == static_cast<int>(racso::ModSrc::Count));
    CHECK(choices(racso::pid::mod(8, "dst")).size() == static_cast<int>(racso::ModDst::Count));
    CHECK(choices(racso::pid::macroDst(4, 4)).size() == static_cast<int>(racso::ModDst::Count));
    CHECK(choices(racso::pid::mod(1, "src"))[0] == "None");
    CHECK(choices(racso::pid::mod(1, "dst"))[0] == "None");
}

TEST_CASE("mod slot ids use helper")
{
    CHECK(racso::pid::mod(3, "amt") == "mod3.amt");
    CHECK(racso::pid::macroDst(2, 4) == "macro2.dst4");
    CHECK(racso::pid::macroAmt(1, 3) == "macro1.amt3");
    CHECK(racso::pid::macro(4) == "macro4");
    CHECK(racso::pid::lfo(2, "rate") == "lfo2.rate");
}

TEST_CASE("every indexed family id exists in the layout")
{
    racso::test::TestProcessor proc;
    for (int s = 1; s <= 8; ++s)
        for (const char* f : { "src", "dst", "amt" })
            CHECK(proc.apvts.getParameter(racso::pid::mod(s, f)) != nullptr);

    for (int m = 1; m <= 4; ++m)
    {
        CHECK(proc.apvts.getParameter(racso::pid::macro(m)) != nullptr);
        for (int k = 1; k <= 4; ++k)
        {
            CHECK(proc.apvts.getParameter(racso::pid::macroDst(m, k)) != nullptr);
            CHECK(proc.apvts.getParameter(racso::pid::macroAmt(m, k)) != nullptr);
        }
    }

    for (int n = 1; n <= 2; ++n)
        for (const char* f : { "wave", "rate", "sync", "div", "fade", "retrig", "poly", "toPitch" })
            CHECK(proc.apvts.getParameter(racso::pid::lfo(n, f)) != nullptr);
}

TEST_CASE("division beats are ascending and match note values")
{
    const auto names = racso::divisionNames();
    REQUIRE(names.size() == 19);
    CHECK(names[0] == "1/32T");
    CHECK(names[18] == "8 bars");

    double prev = 0.0;
    for (int i = 0; i < 19; ++i)
    {
        const double b = racso::divisionBeats(static_cast<racso::Division>(i));
        CHECK(b > prev);
        prev = b;
    }

    CHECK_THAT(racso::divisionBeats(racso::Division::Div1_4), WithinAbs(1.0, 1e-12));
    CHECK_THAT(racso::divisionBeats(racso::Division::Div1_8D), WithinAbs(0.75, 1e-12));
    CHECK_THAT(racso::divisionBeats(racso::Division::Div1_16T), WithinAbs(1.0 / 6.0, 1e-12));
    CHECK_THAT(racso::divisionBeats(racso::Division::Bars1), WithinAbs(4.0, 1e-12));
    CHECK_THAT(racso::divisionBeats(racso::Division::Bars8), WithinAbs(32.0, 1e-12));
}
