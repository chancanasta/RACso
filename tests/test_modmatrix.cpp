#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>

#include "dsp/ModMatrix.h"

using namespace racso;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr int kSrc = static_cast<int>(ModSrc::Count);

float voiceOffset(const VoiceModOffsets& o, ModDst d)
{
    return o.v[static_cast<int>(d)] * modScale(d);
}

struct Setup
{
    std::array<ModSlot, 8> slots{};
    std::array<MacroAssign, 16> macros{};
    std::array<float, 4> macroValues{};
    float src[kSrc] = {};

    void set(ModSrc s, float v) { src[static_cast<int>(s)] = v; }
};
} // namespace

TEST_CASE("matrix sums slots and scales", "[modmatrix]")
{
    Setup s;
    s.slots[0] = { ModSrc::ModWheel, ModDst::Cutoff, 0.5f };
    s.slots[3] = { ModSrc::Lfo1, ModDst::Cutoff, -0.25f };
    s.set(ModSrc::ModWheel, 1.0f);
    s.set(ModSrc::Lfo1, 1.0f);

    ModMatrix m;
    m.setSlots(s.slots, s.macros, s.macroValues);
    VoiceModOffsets o;
    m.computeVoice(s.src, o);

    REQUIRE_THAT(voiceOffset(o, ModDst::Cutoff), WithinAbs(1.25, 1e-5)); // octaves
    REQUIRE(o.v[static_cast<int>(ModDst::Drive)] == 0.0f);
}

TEST_CASE("matrix ignores empty slots and scales every destination", "[modmatrix]")
{
    Setup s;
    s.slots[0] = { ModSrc::None, ModDst::Cutoff, 1.0f };
    s.slots[1] = { ModSrc::ModWheel, ModDst::None, 1.0f };
    s.slots[2] = { ModSrc::Velocity, ModDst::Osc1Pitch, 1.0f };
    s.slots[3] = { ModSrc::Velocity, ModDst::Separation, 1.0f };
    s.slots[4] = { ModSrc::Velocity, ModDst::Lfo2Rate, 1.0f };
    s.slots[5] = { ModSrc::Velocity, ModDst::Pan, -1.0f };
    s.set(ModSrc::ModWheel, 1.0f);
    s.set(ModSrc::Velocity, 1.0f);

    ModMatrix m;
    m.setSlots(s.slots, s.macros, s.macroValues);
    VoiceModOffsets o;
    m.computeVoice(s.src, o);

    CHECK(o.v[static_cast<int>(ModDst::Cutoff)] == 0.0f);
    CHECK_THAT(voiceOffset(o, ModDst::Osc1Pitch), WithinAbs(24.0, 1e-5));  // semitones
    CHECK_THAT(voiceOffset(o, ModDst::Separation), WithinAbs(3.0, 1e-5));  // octaves
    CHECK_THAT(voiceOffset(o, ModDst::Lfo2Rate), WithinAbs(3.0, 1e-5));    // octaves (x8)
    CHECK_THAT(voiceOffset(o, ModDst::Pan), WithinAbs(-1.0, 1e-5));        // normalised
}

TEST_CASE("macro routes as offset", "[modmatrix]")
{
    Setup s;
    s.macroValues[0] = 0.5f;
    s.macros[0] = { ModDst::Drive, 1.0f }; // macro1.dst1 / amt1

    ModMatrix m;
    m.setSlots(s.slots, s.macros, s.macroValues);
    VoiceModOffsets o;
    m.computeVoice(s.src, o);

    REQUIRE_THAT(voiceOffset(o, ModDst::Drive), WithinAbs(12.0, 1e-5)); // dB

    SECTION("macro 3, destination 4 maps to index 11")
    {
        Setup t;
        t.macroValues[2] = 1.0f;
        t.macros[2 * 4 + 3] = { ModDst::ReverbMix, -0.5f };
        m.setSlots(t.slots, t.macros, t.macroValues);
        GlobalModOffsets g;
        m.computeGlobal(t.src, g);
        REQUIRE_THAT(g.reverbMix, WithinAbs(-0.5, 1e-6));
    }
}

TEST_CASE("fx destinations ignore per-voice sources", "[modmatrix]")
{
    Setup s;
    s.slots[0] = { ModSrc::Velocity, ModDst::ReverbMix, 1.0f };
    s.slots[1] = { ModSrc::ModWheel, ModDst::DelayMix, 0.5f };
    s.slots[2] = { ModSrc::FiltEnv, ModDst::ChorusMix, 1.0f };
    s.set(ModSrc::Velocity, 1.0f);
    s.set(ModSrc::FiltEnv, 1.0f);
    s.set(ModSrc::ModWheel, 1.0f);

    ModMatrix m;
    m.setSlots(s.slots, s.macros, s.macroValues);
    GlobalModOffsets g;
    m.computeGlobal(s.src, g);

    REQUIRE(g.reverbMix == 0.0f);
    REQUIRE(g.chorusMix == 0.0f);
    REQUIRE_THAT(g.delayMix, WithinAbs(0.5, 1e-6)); // global source still routes
}
