#include "dsp/Params.h"

#include "dsp/Choices.h"

namespace racso
{
namespace
{

using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

constexpr int kVersion = 1;

juce::ParameterID makeId(const juce::String& id) { return { id, kVersion }; }

template <typename Enum>
constexpr int idx(Enum v) { return static_cast<int>(v); }

// ---- choice name lists (same order as the enums in Choices.h) ----

juce::StringArray waveformNames()
{
    return { "Saw", "Pulse", "Triangle", "Sine", "Custom 1", "Custom 2", "Custom 3", "Custom 4",
             "Custom 5", "Custom 6", "Custom 7", "Custom 8" };
}

juce::StringArray modSrcNames()
{
    return { "None", "LFO 1", "LFO 2", "Filter Env", "Amp Env", "Mod Env", "Velocity", "Key Pitch",
             "Mod Wheel", "Aftertouch", "Expression", "Pitch Bend", "Macro 1", "Macro 2", "Macro 3",
             "Macro 4", "Random Per Note" };
}

juce::StringArray modDstNames()
{
    return { "None", "Osc 1 Pitch", "Osc 2 Pitch", "Osc 1 Shape", "Osc 2 Shape", "Osc 1 PW", "Osc 2 PW",
             "Osc Mix", "Ring Level", "Noise Level", "Cutoff", "Resonance", "Separation", "Drive",
             "Amp Level", "Pan", "LFO 1 Rate", "LFO 2 Rate", "Env Repeat Rate", "Chorus Mix",
             "Delay Mix", "Reverb Mix" };
}

static_assert(static_cast<int>(Waveform::Count) == 12);
static_assert(static_cast<int>(ModSrc::Count) == 17);
static_assert(static_cast<int>(ModDst::Count) == 22);

// ---- builders ----

/** Continuous parameter. centre > 0 applies a skew so that the normalised midpoint maps to
    `centre`; centre <= 0 keeps the range linear. */
void addFloat(Layout& l, const juce::String& id, const juce::String& name, float lo, float hi, float def,
              float centre = 0.0f, const juce::String& unit = {})
{
    juce::NormalisableRange<float> range(lo, hi);
    if (centre > 0.0f)
        range.setSkewForCentre(centre);

    l.add(std::make_unique<juce::AudioParameterFloat>(makeId(id), name, range, def,
                                                      juce::AudioParameterFloatAttributes().withLabel(unit)));
}

void addInt(Layout& l, const juce::String& id, const juce::String& name, int lo, int hi, int def,
            const juce::String& unit = {})
{
    l.add(std::make_unique<juce::AudioParameterInt>(makeId(id), name, lo, hi, def,
                                                    juce::AudioParameterIntAttributes().withLabel(unit)));
}

void addBool(Layout& l, const juce::String& id, const juce::String& name, bool def)
{
    l.add(std::make_unique<juce::AudioParameterBool>(makeId(id), name, def));
}

void addChoice(Layout& l, const juce::String& id, const juce::String& name, const juce::StringArray& choices,
               int def)
{
    l.add(std::make_unique<juce::AudioParameterChoice>(makeId(id), name, choices, def));
}

// ---- groups ----

void addVoice(Layout& l)
{
    addChoice(l, pid::voiceMode, "Play Mode", { "Poly", "Mono", "Duo" }, idx(PlayMode::Poly));
    addInt(l, pid::voicePoly, "Polyphony", 1, 16, 8);
    addBool(l, pid::voiceLegato, "Legato", false);
    addInt(l, pid::voiceUnison, "Unison Voices", 1, 8, 1);
    addFloat(l, pid::voiceUniDetune, "Unison Detune", 0.0f, 100.0f, 15.0f, 0.0f, "cents");
    addFloat(l, pid::voiceUniSpread, "Unison Spread", 0.0f, 1.0f, 0.5f);
    addChoice(l, pid::glideMode, "Glide Mode", { "Off", "Always", "Legato" }, idx(GlideMode::Off));
    addFloat(l, pid::glideTime, "Glide Time", 0.0f, 5.0f, 0.1f, 0.5f, "s");
    addChoice(l, pid::glideType, "Glide Type", { "Time", "Rate" }, idx(GlideType::Time));
    addFloat(l, pid::glideSpread, "Glide Spread", 0.0f, 1.0f, 0.0f);
    addInt(l, pid::voiceBendUp, "Bend Up", 0, 24, 2, "st");
    addInt(l, pid::voiceBendDown, "Bend Down", 0, 24, 2, "st");
    addInt(l, pid::masterOctave, "Master Octave", -2, 2, 0, "oct");
}

void addOscillators(Layout& l)
{
    addChoice(l, pid::osc1Wave, "Osc 1 Wave", waveformNames(), idx(Waveform::Saw));
    addFloat(l, pid::osc1Shape, "Osc 1 Shape", 0.0f, 1.0f, 0.0f);
    addFloat(l, pid::osc1Pw, "Osc 1 Pulse Width", 0.05f, 0.95f, 0.5f);

    addChoice(l, pid::osc2Wave, "Osc 2 Wave", waveformNames(), idx(Waveform::Pulse));
    addFloat(l, pid::osc2Shape, "Osc 2 Shape", 0.0f, 1.0f, 0.0f);
    addFloat(l, pid::osc2Pw, "Osc 2 Pulse Width", 0.05f, 0.95f, 0.5f);
    addInt(l, pid::osc2Octave, "Osc 2 Octave", -2, 2, 0, "oct");
    addInt(l, pid::osc2Semi, "Osc 2 Semitone", -12, 12, 0, "st");
    addFloat(l, pid::osc2Fine, "Osc 2 Fine", -100.0f, 100.0f, 7.0f, 0.0f, "cents");
    addBool(l, pid::osc2Sync, "Osc 2 Sync", false);
}

void addMixer(Layout& l)
{
    addFloat(l, pid::mixBalance, "Osc Balance", 0.0f, 1.0f, 0.5f);
    addFloat(l, pid::mixRing, "Ring Mod Level", 0.0f, 1.0f, 0.0f);
    addFloat(l, pid::mixNoise, "Noise Level", 0.0f, 1.0f, 0.0f);
    addChoice(l, pid::mixNoiseType, "Noise Type", { "White", "Pink" }, idx(NoiseType::White));
}

void addFilter(Layout& l)
{
    addChoice(l, pid::fltMode, "Filter Mode", { "LP24", "HP24", "BP", "Notch", "LP12" }, idx(FilterMode::LP24));
    addFloat(l, pid::fltCutoff, "Cutoff", 20.0f, 20000.0f, 6000.0f, 1000.0f, "Hz");
    addFloat(l, pid::fltRes, "Resonance", 0.0f, 1.0f, 0.15f);
    addFloat(l, pid::fltSep, "Separation", -3.0f, 3.0f, 0.0f, 0.0f, "oct");
    addFloat(l, pid::fltDrive, "Drive", 0.0f, 24.0f, 0.0f, 0.0f, "dB");
    addFloat(l, pid::fltKeytrack, "Key Tracking", 0.0f, 1.0f, 0.5f);
    addFloat(l, pid::fltEnvAmt, "Filter Env Amount", -1.0f, 1.0f, 0.35f);
    addFloat(l, pid::fltLfoAmt, "Filter LFO Amount", 0.0f, 1.0f, 0.0f);
    addChoice(l, pid::fltLfoSrc, "Filter LFO Source", { "LFO 1", "LFO 2" }, 0);
}

void addEnvelopes(Layout& l)
{
    // Filter envelope
    addFloat(l, pid::fenvDelay, "Filter Env Delay", 0.0f, 5.0f, 0.0f, 0.5f, "s");
    addFloat(l, pid::fenvAttack, "Filter Env Attack", 0.0005f, 20.0f, 0.005f, 0.3f, "s");
    addFloat(l, pid::fenvDecay, "Filter Env Decay", 0.0005f, 20.0f, 0.4f, 0.3f, "s");
    addFloat(l, pid::fenvSustain, "Filter Env Sustain", 0.0f, 1.0f, 0.3f);
    addFloat(l, pid::fenvRelease, "Filter Env Release", 0.0005f, 20.0f, 0.3f, 0.3f, "s");
    addBool(l, pid::fenvRepeat, "Filter Env Repeat", false);
    addFloat(l, pid::fenvRepeatRate, "Filter Env Repeat Rate", 0.1f, 20.0f, 2.0f, 2.0f, "Hz");
    addBool(l, pid::fenvRepeatSync, "Filter Env Repeat Sync", false);
    addChoice(l, pid::fenvRepeatDiv, "Filter Env Repeat Division", divisionNames(), idx(Division::Div1_8));
    addFloat(l, pid::fenvToPitch, "Filter Env To Pitch", -12.0f, 12.0f, 0.0f, 0.0f, "st");

    // Amp envelope
    addFloat(l, pid::aenvAttack, "Amp Env Attack", 0.0005f, 20.0f, 0.002f, 0.3f, "s");
    addFloat(l, pid::aenvDecay, "Amp Env Decay", 0.0005f, 20.0f, 0.3f, 0.3f, "s");
    addFloat(l, pid::aenvSustain, "Amp Env Sustain", 0.0f, 1.0f, 0.8f);
    addFloat(l, pid::aenvRelease, "Amp Env Release", 0.0005f, 20.0f, 0.25f, 0.3f, "s");

    // Mod envelope
    addFloat(l, pid::menvAttack, "Mod Env Attack", 0.0005f, 20.0f, 0.01f, 0.3f, "s");
    addFloat(l, pid::menvDecay, "Mod Env Decay", 0.0005f, 20.0f, 0.5f, 0.3f, "s");
    addChoice(l, pid::menvMode, "Mod Env Mode", { "AD", "AR" }, idx(ModEnvMode::AD));

    // Velocity
    addFloat(l, pid::velEnvAmt, "Velocity To Filter Env", 0.0f, 1.0f, 0.3f);
    addFloat(l, pid::velAttack, "Velocity To Attack", 0.0f, 1.0f, 0.0f);
    addFloat(l, pid::velRelease, "Velocity To Release", 0.0f, 1.0f, 0.0f);
    addFloat(l, pid::velAmp, "Velocity To Amp", 0.0f, 1.0f, 0.5f);
}

void addLfos(Layout& l)
{
    const juce::StringArray waves { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Sample & Hold",
                                    "Smooth Random" };
    static_assert(static_cast<int>(LfoWave::Count) == 7);

    for (int n = 1; n <= 2; ++n)
    {
        const juce::String prefix = "LFO " + juce::String(n) + " ";
        addChoice(l, pid::lfo(n, "wave"), prefix + "Wave", waves, idx(LfoWave::Triangle));
        addFloat(l, pid::lfo(n, "rate"), prefix + "Rate", 0.02f, 50.0f, 4.0f, 4.0f, "Hz");
        addBool(l, pid::lfo(n, "sync"), prefix + "Sync", false);
        addChoice(l, pid::lfo(n, "div"), prefix + "Division", divisionNames(), idx(Division::Div1_4));
        addFloat(l, pid::lfo(n, "fade"), prefix + "Fade In", 0.0f, 10.0f, 0.0f, 1.0f, "s");
        addBool(l, pid::lfo(n, "retrig"), prefix + "Retrigger", false);
        addBool(l, pid::lfo(n, "poly"), prefix + "Poly", true);
        addFloat(l, pid::lfo(n, "toPitch"), prefix + "To Pitch", 0.0f, 12.0f, 0.0f, 2.0f, "st");
    }
}

void addModulation(Layout& l)
{
    for (int s = 1; s <= 8; ++s)
    {
        const juce::String prefix = "Mod " + juce::String(s) + " ";
        addChoice(l, pid::mod(s, "src"), prefix + "Source", modSrcNames(), idx(ModSrc::None));
        addChoice(l, pid::mod(s, "dst"), prefix + "Destination", modDstNames(), idx(ModDst::None));
        addFloat(l, pid::mod(s, "amt"), prefix + "Amount", -1.0f, 1.0f, 0.0f);
    }

    for (int m = 1; m <= 4; ++m)
    {
        const juce::String prefix = "Macro " + juce::String(m);
        addFloat(l, pid::macro(m), prefix, 0.0f, 1.0f, 0.0f);

        for (int k = 1; k <= 4; ++k)
        {
            addChoice(l, pid::macroDst(m, k), prefix + " Destination " + juce::String(k), modDstNames(),
                      idx(ModDst::None));
            addFloat(l, pid::macroAmt(m, k), prefix + " Amount " + juce::String(k), -1.0f, 1.0f, 0.0f);
        }
    }
}

void addArp(Layout& l)
{
    addBool(l, pid::arpOn, "Arp On", false);
    addChoice(l, pid::arpMode, "Arp Mode", { "Up", "Down", "Up/Down", "Order", "Random" }, idx(ArpMode::Up));
    addInt(l, pid::arpOctaves, "Arp Octaves", 1, 4, 1, "oct");
    addFloat(l, pid::arpRate, "Arp Rate", 0.5f, 20.0f, 6.0f, 6.0f, "Hz");
    addBool(l, pid::arpSync, "Arp Sync", true);
    addChoice(l, pid::arpDiv, "Arp Division", divisionNames(), idx(Division::Div1_16));
    addFloat(l, pid::arpGate, "Arp Gate", 0.05f, 1.0f, 0.6f);
    addBool(l, pid::arpLatch, "Arp Latch", false);
    addFloat(l, pid::arpSwing, "Arp Swing", 0.0f, 0.75f, 0.0f);
    addBool(l, pid::chordOn, "Chord On", false);
    addFloat(l, pid::tempoInternal, "Internal Tempo", 40.0f, 240.0f, 120.0f, 0.0f, "BPM");
}

void addEffects(Layout& l)
{
    // Chorus
    addBool(l, pid::chorusOn, "Chorus On", true);
    addChoice(l, pid::chorusMode, "Chorus Mode", { "Two", "Four" }, idx(ChorusMode::Two));
    addFloat(l, pid::chorusRate, "Chorus Rate", 0.05f, 5.0f, 0.6f, 0.6f, "Hz");
    addFloat(l, pid::chorusDepth, "Chorus Depth", 0.0f, 1.0f, 0.5f);
    addFloat(l, pid::chorusMix, "Chorus Mix", 0.0f, 1.0f, 0.35f);

    // Delay
    addBool(l, pid::delayOn, "Delay On", false);
    addFloat(l, pid::delayTimeL, "Delay Time L", 0.001f, 2.0f, 0.375f, 0.3f, "s");
    addFloat(l, pid::delayTimeR, "Delay Time R", 0.001f, 2.0f, 0.5f, 0.3f, "s");
    addBool(l, pid::delaySync, "Delay Sync", true);
    addChoice(l, pid::delayDivL, "Delay Division L", divisionNames(), idx(Division::Div1_8D));
    addChoice(l, pid::delayDivR, "Delay Division R", divisionNames(), idx(Division::Div1_4));
    addFloat(l, pid::delayFeedback, "Delay Feedback", 0.0f, 0.95f, 0.35f);
    addBool(l, pid::delayPingpong, "Delay Ping-Pong", false);
    addFloat(l, pid::delayLowpass, "Delay Lowpass", 500.0f, 20000.0f, 8000.0f, 4000.0f, "Hz");
    addFloat(l, pid::delayHighpass, "Delay Highpass", 20.0f, 2000.0f, 120.0f, 200.0f, "Hz");
    addFloat(l, pid::delayDuck, "Delay Duck", 0.0f, 1.0f, 0.0f);
    addFloat(l, pid::delayMix, "Delay Mix", 0.0f, 1.0f, 0.25f);

    // Reverb
    addBool(l, pid::reverbOn, "Reverb On", false);
    addFloat(l, pid::reverbSize, "Reverb Size", 0.0f, 1.0f, 0.6f);
    addFloat(l, pid::reverbDecay, "Reverb Decay", 0.1f, 20.0f, 2.5f, 2.5f, "s");
    addFloat(l, pid::reverbPredelay, "Reverb Predelay", 0.0f, 0.2f, 0.02f, 0.0f, "s");
    addFloat(l, pid::reverbDamping, "Reverb Damping", 0.0f, 1.0f, 0.4f);
    addFloat(l, pid::reverbMod, "Reverb Modulation", 0.0f, 1.0f, 0.3f);
    addFloat(l, pid::reverbMix, "Reverb Mix", 0.0f, 1.0f, 0.2f);
}

void addOutput(Layout& l)
{
    addFloat(l, pid::outVolume, "Volume", -60.0f, 6.0f, -6.0f, 0.0f, "dB");
    addChoice(l, pid::outPanMode, "Pan Mode", { "Centre", "Alternate", "Spread" }, idx(PanMode::Centre));
}

} // namespace

Layout createLayout()
{
    Layout layout;
    addVoice(layout);
    addOscillators(layout);
    addMixer(layout);
    addFilter(layout);
    addEnvelopes(layout);
    addLfos(layout);
    addModulation(layout);
    addArp(layout);
    addEffects(layout);
    addOutput(layout);
    return layout;
}

} // namespace racso
