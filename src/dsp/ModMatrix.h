#pragma once

#include <array>
#include <cstdint>

#include "dsp/Choices.h"
#include "dsp/ModTypes.h"

namespace racso
{
// One mod-matrix slot (modS.src / modS.dst / modS.amt).
struct ModSlot
{
    ModSrc src = ModSrc::None;
    ModDst dst = ModDst::None;
    float amt = 0.0f; // -1..1
};

// One macro assignment (macroM.dstK / macroM.amtK), stored at index (M-1) * 4 + (K-1).
struct MacroAssign
{
    ModDst dst = ModDst::None;
    float amt = 0.0f; // -1..1
};

// Destination scaling at amount +-1 (what the voice multiplies an offset by): pitch +-24 st,
// cutoff +-5 oct, separation +-3 oct, drive +-24 dB, LFO / repeat rate +-3 oct (x/÷ 8); every
// other destination +-1.0 of its normalised range.
constexpr float modScale(ModDst d) noexcept
{
    switch (d)
    {
        case ModDst::Osc1Pitch:
        case ModDst::Osc2Pitch: return 24.0f;
        case ModDst::Cutoff: return 5.0f;
        case ModDst::Separation: return 3.0f;
        case ModDst::Drive: return 24.0f;
        case ModDst::Lfo1Rate:
        case ModDst::Lfo2Rate:
        case ModDst::EnvRepeatRate: return 3.0f;
        default: return 1.0f;
    }
}

// Sources that are the same for every voice (usable by the global FX destinations).
constexpr bool isGlobalSource(ModSrc s) noexcept
{
    switch (s)
    {
        case ModSrc::Lfo1:
        case ModSrc::Lfo2:
        case ModSrc::ModWheel:
        case ModSrc::Aftertouch:
        case ModSrc::Expression:
        case ModSrc::PitchBend:
        case ModSrc::Macro1:
        case ModSrc::Macro2:
        case ModSrc::Macro3:
        case ModSrc::Macro4: return true;
        default: return false;
    }
}

constexpr bool isFxDestination(ModDst d) noexcept
{
    return d == ModDst::ChorusMix || d == ModDst::DelayMix || d == ModDst::ReverbMix;
}

// 8-slot modulation matrix plus macro offsets. Offsets are unscaled sums of
// (source value * amount) and (macro value * macro amount), i.e. values around [-1, 1] that the
// consumer scales per destination (modScale). Allocation-free; setSlots() is cheap enough to
// call every sub-block.
//
// FX destinations are global: computeGlobal() uses only global sources (mono LFOs, wheel,
// aftertouch, expression, bend, macros); per-voice sources routed to an FX mix are ignored.
// A poly LFO's global source value is 0 (the engine leaves it unset), so it is ignored too.
class ModMatrix
{
public:
    void setSlots(const std::array<ModSlot, 8>& slots, const std::array<MacroAssign, 16>& macros,
                  const std::array<float, 4>& macroValues) noexcept;

    // src: ModSrc::Count source values (per-voice and global entries filled).
    void computeVoice(const float* src, VoiceModOffsets& out) const noexcept;

    // globalSrc: ModSrc::Count values; only the global sources are read.
    void computeGlobal(const float* globalSrc, GlobalModOffsets& out) const noexcept;

private:
    struct Route
    {
        uint8_t src = 0, dst = 0;
        float amt = 0.0f;
    };

    std::array<Route, 8> routes_{};
    int numRoutes_ = 0;
    float macroOffset_[static_cast<int>(ModDst::Count)] = {};
};
} // namespace racso
