#include "dsp/ParamSnapshot.h"

#include <cmath>

#include "dsp/Params.h"

namespace racso
{
namespace
{
std::atomic<float>* resolve(const juce::AudioProcessorValueTreeState& apvts, const juce::String& id)
{
    auto* p = apvts.getRawParameterValue(id);
    jassert(p != nullptr); // every ID comes from the frozen table
    return p;
}

float f(const std::atomic<float>* p) noexcept
{
    return p != nullptr ? p->load(std::memory_order_relaxed) : 0.0f;
}

int i(const std::atomic<float>* p) noexcept
{
    return static_cast<int>(std::lround(f(p)));
}

bool b(const std::atomic<float>* p) noexcept
{
    return f(p) >= 0.5f;
}

template <typename Enum>
Enum e(const std::atomic<float>* p) noexcept
{
    const int v = i(p);
    const int count = static_cast<int>(Enum::Count);
    return static_cast<Enum>(v < 0 ? 0 : (v >= count ? count - 1 : v));
}
} // namespace

ParamSnapshot::ParamSnapshot(const juce::AudioProcessorValueTreeState& apvts)
{
    auto r = [&apvts](const juce::String& id) { return resolve(apvts, id); };
    Ptrs& p = p_;

    p.voiceMode = r(pid::voiceMode);
    p.voicePoly = r(pid::voicePoly);
    p.voiceLegato = r(pid::voiceLegato);
    p.voiceUnison = r(pid::voiceUnison);
    p.voiceUniDetune = r(pid::voiceUniDetune);
    p.voiceUniSpread = r(pid::voiceUniSpread);
    p.glideMode = r(pid::glideMode);
    p.glideTime = r(pid::glideTime);
    p.glideType = r(pid::glideType);
    p.glideSpread = r(pid::glideSpread);
    p.bendUp = r(pid::voiceBendUp);
    p.bendDown = r(pid::voiceBendDown);
    p.masterOctave = r(pid::masterOctave);

    p.osc1Wave = r(pid::osc1Wave);
    p.osc1Shape = r(pid::osc1Shape);
    p.osc1Pw = r(pid::osc1Pw);
    p.osc2Wave = r(pid::osc2Wave);
    p.osc2Shape = r(pid::osc2Shape);
    p.osc2Pw = r(pid::osc2Pw);
    p.osc2Octave = r(pid::osc2Octave);
    p.osc2Semi = r(pid::osc2Semi);
    p.osc2Fine = r(pid::osc2Fine);
    p.osc2Sync = r(pid::osc2Sync);

    p.mixBalance = r(pid::mixBalance);
    p.mixRing = r(pid::mixRing);
    p.mixNoise = r(pid::mixNoise);
    p.mixNoiseType = r(pid::mixNoiseType);

    p.fltMode = r(pid::fltMode);
    p.fltCutoff = r(pid::fltCutoff);
    p.fltRes = r(pid::fltRes);
    p.fltSep = r(pid::fltSep);
    p.fltDrive = r(pid::fltDrive);
    p.fltKeytrack = r(pid::fltKeytrack);
    p.fltEnvAmt = r(pid::fltEnvAmt);
    p.fltLfoAmt = r(pid::fltLfoAmt);
    p.fltLfoSrc = r(pid::fltLfoSrc);

    p.fenvDelay = r(pid::fenvDelay);
    p.fenvAttack = r(pid::fenvAttack);
    p.fenvDecay = r(pid::fenvDecay);
    p.fenvSustain = r(pid::fenvSustain);
    p.fenvRelease = r(pid::fenvRelease);
    p.fenvRepeat = r(pid::fenvRepeat);
    p.fenvRepeatRate = r(pid::fenvRepeatRate);
    p.fenvRepeatSync = r(pid::fenvRepeatSync);
    p.fenvRepeatDiv = r(pid::fenvRepeatDiv);
    p.fenvToPitch = r(pid::fenvToPitch);

    p.aenvAttack = r(pid::aenvAttack);
    p.aenvDecay = r(pid::aenvDecay);
    p.aenvSustain = r(pid::aenvSustain);
    p.aenvRelease = r(pid::aenvRelease);

    p.menvAttack = r(pid::menvAttack);
    p.menvDecay = r(pid::menvDecay);
    p.menvMode = r(pid::menvMode);

    p.velEnvAmt = r(pid::velEnvAmt);
    p.velAttack = r(pid::velAttack);
    p.velRelease = r(pid::velRelease);
    p.velAmp = r(pid::velAmp);

    for (int n = 0; n < 2; ++n)
    {
        p.lfoWave[n] = r(pid::lfo(n + 1, "wave"));
        p.lfoRate[n] = r(pid::lfo(n + 1, "rate"));
        p.lfoSync[n] = r(pid::lfo(n + 1, "sync"));
        p.lfoDiv[n] = r(pid::lfo(n + 1, "div"));
        p.lfoFade[n] = r(pid::lfo(n + 1, "fade"));
        p.lfoRetrig[n] = r(pid::lfo(n + 1, "retrig"));
        p.lfoPoly[n] = r(pid::lfo(n + 1, "poly"));
        p.lfoToPitch[n] = r(pid::lfo(n + 1, "toPitch"));
    }

    for (int s = 0; s < 8; ++s)
    {
        p.modSrc[s] = r(pid::mod(s + 1, "src"));
        p.modDst[s] = r(pid::mod(s + 1, "dst"));
        p.modAmt[s] = r(pid::mod(s + 1, "amt"));
    }

    for (int m = 0; m < 4; ++m)
    {
        p.macro[m] = r(pid::macro(m + 1));
        for (int k = 0; k < 4; ++k)
        {
            p.macroDst[m * 4 + k] = r(pid::macroDst(m + 1, k + 1));
            p.macroAmt[m * 4 + k] = r(pid::macroAmt(m + 1, k + 1));
        }
    }

    p.arpOn = r(pid::arpOn);
    p.arpMode = r(pid::arpMode);
    p.arpOctaves = r(pid::arpOctaves);
    p.arpRate = r(pid::arpRate);
    p.arpSync = r(pid::arpSync);
    p.arpDiv = r(pid::arpDiv);
    p.arpGate = r(pid::arpGate);
    p.arpLatch = r(pid::arpLatch);
    p.arpSwing = r(pid::arpSwing);
    p.chordOn = r(pid::chordOn);
    p.tempoInternal = r(pid::tempoInternal);

    p.chorusOn = r(pid::chorusOn);
    p.chorusMode = r(pid::chorusMode);
    p.chorusRate = r(pid::chorusRate);
    p.chorusDepth = r(pid::chorusDepth);
    p.chorusMix = r(pid::chorusMix);

    p.delayOn = r(pid::delayOn);
    p.delayTimeL = r(pid::delayTimeL);
    p.delayTimeR = r(pid::delayTimeR);
    p.delaySync = r(pid::delaySync);
    p.delayDivL = r(pid::delayDivL);
    p.delayDivR = r(pid::delayDivR);
    p.delayFeedback = r(pid::delayFeedback);
    p.delayPingpong = r(pid::delayPingpong);
    p.delayLowpass = r(pid::delayLowpass);
    p.delayHighpass = r(pid::delayHighpass);
    p.delayDuck = r(pid::delayDuck);
    p.delayMix = r(pid::delayMix);

    p.reverbOn = r(pid::reverbOn);
    p.reverbSize = r(pid::reverbSize);
    p.reverbDecay = r(pid::reverbDecay);
    p.reverbPredelay = r(pid::reverbPredelay);
    p.reverbDamping = r(pid::reverbDamping);
    p.reverbMod = r(pid::reverbMod);
    p.reverbMix = r(pid::reverbMix);

    p.outVolume = r(pid::outVolume);
    p.outPanMode = r(pid::outPanMode);

    read(apvts);
}

void ParamSnapshot::read(const juce::AudioProcessorValueTreeState& apvts) noexcept
{
    juce::ignoreUnused(apvts); // pointers were resolved from it in the constructor
    const Ptrs& p = p_;

    // Voice configuration.
    voice.mode = e<PlayMode>(p.voiceMode);
    voice.polyphony = i(p.voicePoly);
    voice.legato = b(p.voiceLegato);
    voice.unison = i(p.voiceUnison);
    voice.uniDetuneCents = f(p.voiceUniDetune);
    voice.uniSpread = f(p.voiceUniSpread);
    voice.glideMode = e<GlideMode>(p.glideMode);
    voice.glideTime = f(p.glideTime);
    voice.glideType = e<GlideType>(p.glideType);
    voice.glideSpread = f(p.glideSpread);
    voice.panMode = e<PanMode>(p.outPanMode);
    bendUp = i(p.bendUp);
    bendDown = i(p.bendDown);
    masterOctave = i(p.masterOctave);

    // Oscillators / mixer.
    vp.wave[0] = e<Waveform>(p.osc1Wave);
    vp.wave[1] = e<Waveform>(p.osc2Wave);
    vp.shape[0] = f(p.osc1Shape);
    vp.shape[1] = f(p.osc2Shape);
    vp.pw[0] = f(p.osc1Pw);
    vp.pw[1] = f(p.osc2Pw);
    vp.osc2Octave = i(p.osc2Octave);
    vp.osc2Semi = i(p.osc2Semi);
    vp.osc2FineCents = f(p.osc2Fine);
    vp.sync = b(p.osc2Sync);
    vp.balance = f(p.mixBalance);
    vp.ring = f(p.mixRing);
    vp.noise = f(p.mixNoise);
    vp.noiseType = e<NoiseType>(p.mixNoiseType);

    // Filter.
    vp.fmode = e<FilterMode>(p.fltMode);
    vp.cutoffHz = f(p.fltCutoff);
    vp.res = f(p.fltRes);
    vp.sepOct = f(p.fltSep);
    vp.driveDb = f(p.fltDrive);
    vp.keytrack = f(p.fltKeytrack);
    vp.envAmt = f(p.fltEnvAmt);
    vp.lfoAmt = f(p.fltLfoAmt);
    vp.lfoSrc = i(p.fltLfoSrc) == 1 ? 1 : 0;

    // Envelopes.
    vp.fenv.delay = f(p.fenvDelay);
    vp.fenv.attack = f(p.fenvAttack);
    vp.fenv.decay = f(p.fenvDecay);
    vp.fenv.sustain = f(p.fenvSustain);
    vp.fenv.release = f(p.fenvRelease);
    vp.fenv.repeat = b(p.fenvRepeat);
    fenvRepeatRateHz = f(p.fenvRepeatRate);
    fenvRepeatSync = b(p.fenvRepeatSync);
    fenvRepeatDiv = e<Division>(p.fenvRepeatDiv);
    vp.fenv.repeatHz = fenvRepeatRateHz; // the engine replaces it when synced
    vp.fenvToPitch = f(p.fenvToPitch);

    vp.aenv.delay = 0.0f;
    vp.aenv.attack = f(p.aenvAttack);
    vp.aenv.decay = f(p.aenvDecay);
    vp.aenv.sustain = f(p.aenvSustain);
    vp.aenv.release = f(p.aenvRelease);
    vp.aenv.repeat = false;

    vp.menvA = f(p.menvAttack);
    vp.menvD = f(p.menvDecay);
    vp.menvMode = e<ModEnvMode>(p.menvMode);

    vp.velEnvAmt = f(p.velEnvAmt);
    vp.velAttack = f(p.velAttack);
    vp.velRelease = f(p.velRelease);
    vp.velAmp = f(p.velAmp);

    // LFOs.
    for (int n = 0; n < 2; ++n)
    {
        LfoParams& l = vp.lfo[n];
        l.wave = e<LfoWave>(p.lfoWave[n]);
        lfoRateHz[n] = f(p.lfoRate[n]);
        lfoSync[n] = b(p.lfoSync[n]);
        lfoDiv[n] = e<Division>(p.lfoDiv[n]);
        l.hz = lfoRateHz[n]; // the engine replaces it when synced
        l.fade = f(p.lfoFade[n]);
        l.retrig = b(p.lfoRetrig[n]);
        l.poly = b(p.lfoPoly[n]);
        vp.lfoToPitch[n] = f(p.lfoToPitch[n]);
    }
    vp.pan = 0.0f;
    vp.bend = 0.0f;

    // Modulation.
    for (size_t s = 0; s < 8; ++s)
    {
        slots[s].src = e<ModSrc>(p.modSrc[s]);
        slots[s].dst = e<ModDst>(p.modDst[s]);
        slots[s].amt = f(p.modAmt[s]);
    }
    for (size_t m = 0; m < 4; ++m)
    {
        macroValues[m] = f(p.macro[m]);
        for (size_t k = 0; k < 4; ++k)
        {
            macros[m * 4 + k].dst = e<ModDst>(p.macroDst[m * 4 + k]);
            macros[m * 4 + k].amt = f(p.macroAmt[m * 4 + k]);
        }
    }

    // Arp / chord / tempo.
    arp.on = b(p.arpOn);
    arp.mode = e<ArpMode>(p.arpMode);
    arp.octaves = i(p.arpOctaves);
    arp.rateHz = f(p.arpRate);
    arp.sync = b(p.arpSync);
    arp.div = e<Division>(p.arpDiv);
    arp.gate = f(p.arpGate);
    arp.latch = b(p.arpLatch);
    arp.swing = f(p.arpSwing);
    chordOn = b(p.chordOn);
    tempoInternal = f(p.tempoInternal);

    // Effects.
    fx.chorus.on = b(p.chorusOn);
    fx.chorus.mode = e<ChorusMode>(p.chorusMode);
    fx.chorus.rateHz = f(p.chorusRate);
    fx.chorus.depth = f(p.chorusDepth);
    fx.chorus.mix = f(p.chorusMix);

    fx.delay.on = b(p.delayOn);
    fx.delay.timeL = f(p.delayTimeL);
    fx.delay.timeR = f(p.delayTimeR);
    fx.delay.sync = b(p.delaySync);
    fx.delay.divL = e<Division>(p.delayDivL);
    fx.delay.divR = e<Division>(p.delayDivR);
    fx.delay.feedback = f(p.delayFeedback);
    fx.delay.pingpong = b(p.delayPingpong);
    fx.delay.lowpassHz = f(p.delayLowpass);
    fx.delay.highpassHz = f(p.delayHighpass);
    fx.delay.duck = f(p.delayDuck);
    fx.delay.mix = f(p.delayMix);

    fx.reverb.on = b(p.reverbOn);
    fx.reverb.size = f(p.reverbSize);
    fx.reverb.decay = f(p.reverbDecay);
    fx.reverb.predelay = f(p.reverbPredelay);
    fx.reverb.damping = f(p.reverbDamping);
    fx.reverb.mod = f(p.reverbMod);
    fx.reverb.mix = f(p.reverbMix);

    // Output.
    outGainLinear = std::pow(10.0f, f(p.outVolume) * 0.05f);
}
} // namespace racso
