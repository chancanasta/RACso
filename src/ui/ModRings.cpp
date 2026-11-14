#include "ui/ModRings.h"

#include "dsp/Params.h"
#include "ui/widgets/Knob.h"

namespace racso
{
namespace
{
constexpr int kSlots = 8, kMacros = 4, kAssignments = 4;

int choiceIndex(juce::AudioProcessorValueTreeState& apvts, const juce::String& id)
{
    const auto* v = apvts.getRawParameterValue(id);
    return v != nullptr ? juce::roundToInt(v->load()) : 0;
}

float floatValue(juce::AudioProcessorValueTreeState& apvts, const juce::String& id)
{
    const auto* v = apvts.getRawParameterValue(id);
    return v != nullptr ? v->load() : 0.0f;
}
} // namespace

ModRings::ModRings(juce::AudioProcessorValueTreeState& apvts, const std::map<juce::String, juce::Component*>& controls)
    : apvts_(apvts), controls_(controls)
{
    for (int s = 1; s <= kSlots; ++s)
        for (const char* field : { "src", "dst", "amt" })
            listened_.add(pid::mod(s, field));
    for (int m = 1; m <= kMacros; ++m)
        for (int k = 1; k <= kAssignments; ++k)
        {
            listened_.add(pid::macroDst(m, k));
            listened_.add(pid::macroAmt(m, k));
        }
    for (const auto& id : listened_)
        apvts_.addParameterListener(id, this);
    handleAsyncUpdate(); // the patch may already modulate something
}

ModRings::~ModRings()
{
    for (const auto& id : listened_)
        apvts_.removeParameterListener(id, this);
    cancelPendingUpdate();
}

juce::String ModRings::paramFor(ModDst d)
{
    switch (d)
    {
        case ModDst::Osc1Shape: return pid::osc1Shape;
        case ModDst::Osc2Shape: return pid::osc2Shape;
        case ModDst::Osc1PW: return pid::osc1Pw;
        case ModDst::Osc2PW: return pid::osc2Pw;
        case ModDst::OscMix: return pid::mixBalance;
        case ModDst::RingLevel: return pid::mixRing;
        case ModDst::NoiseLevel: return pid::mixNoise;
        case ModDst::Cutoff: return pid::fltCutoff;
        case ModDst::Resonance: return pid::fltRes;
        case ModDst::Separation: return pid::fltSep;
        case ModDst::Drive: return pid::fltDrive;
        case ModDst::Lfo1Rate: return pid::lfo(1, "rate");
        case ModDst::Lfo2Rate: return pid::lfo(2, "rate");
        case ModDst::EnvRepeatRate: return pid::fenvRepeatRate;
        case ModDst::ChorusMix: return pid::chorusMix;
        case ModDst::DelayMix: return pid::delayMix;
        case ModDst::ReverbMix: return pid::reverbMix;
        case ModDst::None:
        case ModDst::Osc1Pitch:
        case ModDst::Osc2Pitch:
        case ModDst::AmpLevel:
        case ModDst::Pan:
        case ModDst::Count: break;
    }
    return {};
}

ModRings::Sums ModRings::sums(juce::AudioProcessorValueTreeState& apvts)
{
    Sums out {};
    const auto add = [&out](int dst, float amount)
    {
        if (dst > 0 && dst < static_cast<int>(ModDst::Count))
            out[static_cast<size_t>(dst)] += amount;
    };
    for (int s = 1; s <= kSlots; ++s)
        if (choiceIndex(apvts, pid::mod(s, "src")) != static_cast<int>(ModSrc::None))
            add(choiceIndex(apvts, pid::mod(s, "dst")), floatValue(apvts, pid::mod(s, "amt")));
    for (int m = 1; m <= kMacros; ++m)
        for (int k = 1; k <= kAssignments; ++k)
            add(choiceIndex(apvts, pid::macroDst(m, k)), floatValue(apvts, pid::macroAmt(m, k)));
    for (auto& v : out)
        v = juce::jlimit(-1.0f, 1.0f, v);
    return out;
}

void ModRings::handleAsyncUpdate()
{
    const auto s = sums(apvts_);
    for (int d = 1; d < static_cast<int>(ModDst::Count); ++d)
    {
        const auto id = paramFor(static_cast<ModDst>(d));
        if (id.isEmpty())
            continue;
        if (const auto it = controls_.find(id); it != controls_.end())
            if (auto* knob = dynamic_cast<Knob*>(it->second))
                knob->setModulationAmount(s[static_cast<size_t>(d)]);
    }
}
} // namespace racso
