#include "dsp/ModMatrix.h"

#include <algorithm>

namespace racso
{
namespace
{
constexpr int kDst = static_cast<int>(ModDst::Count);
constexpr int kSrc = static_cast<int>(ModSrc::Count);
} // namespace

void ModMatrix::setSlots(const std::array<ModSlot, 8>& slots, const std::array<MacroAssign, 16>& macros,
                         const std::array<float, 4>& macroValues) noexcept
{
    numRoutes_ = 0;
    for (const ModSlot& s : slots)
    {
        const int si = static_cast<int>(s.src), di = static_cast<int>(s.dst);
        if (si <= 0 || si >= kSrc || di <= 0 || di >= kDst || s.amt == 0.0f)
            continue;
        routes_[static_cast<size_t>(numRoutes_++)] = { static_cast<uint8_t>(si), static_cast<uint8_t>(di), s.amt };
    }

    std::fill(std::begin(macroOffset_), std::end(macroOffset_), 0.0f);
    for (size_t m = 0; m < 4; ++m)
    {
        for (size_t k = 0; k < 4; ++k)
        {
            const MacroAssign& a = macros[m * 4 + k];
            const int di = static_cast<int>(a.dst);
            if (di <= 0 || di >= kDst)
                continue;
            macroOffset_[di] += macroValues[m] * a.amt;
        }
    }
}

void ModMatrix::computeVoice(const float* src, VoiceModOffsets& out) const noexcept
{
    std::copy(std::begin(macroOffset_), std::end(macroOffset_), out.v);
    for (int i = 0; i < numRoutes_; ++i)
    {
        const Route& r = routes_[static_cast<size_t>(i)];
        out.v[r.dst] += src[r.src] * r.amt;
    }
}

void ModMatrix::computeGlobal(const float* globalSrc, GlobalModOffsets& out) const noexcept
{
    float fx[kDst] = {};
    for (int i = 0; i < numRoutes_; ++i)
    {
        const Route& r = routes_[static_cast<size_t>(i)];
        if (isFxDestination(static_cast<ModDst>(r.dst)) && isGlobalSource(static_cast<ModSrc>(r.src)))
            fx[r.dst] += globalSrc[r.src] * r.amt;
    }
    out.chorusMix = macroOffset_[static_cast<int>(ModDst::ChorusMix)] + fx[static_cast<int>(ModDst::ChorusMix)];
    out.delayMix = macroOffset_[static_cast<int>(ModDst::DelayMix)] + fx[static_cast<int>(ModDst::DelayMix)];
    out.reverbMix = macroOffset_[static_cast<int>(ModDst::ReverbMix)] + fx[static_cast<int>(ModDst::ReverbMix)];
}
} // namespace racso
