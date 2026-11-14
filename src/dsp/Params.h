#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <string>

namespace racso
{

/** Total number of parameters produced by createLayout(). */
inline constexpr int kParameterCount = 170;

/** Parameter IDs. Frozen: later tasks may add IDs but never rename these. */
namespace pid
{
// Voice
inline constexpr const char* voiceMode = "voice.mode";
inline constexpr const char* voicePoly = "voice.poly";
inline constexpr const char* voiceLegato = "voice.legato";
inline constexpr const char* voiceUnison = "voice.unison";
inline constexpr const char* voiceUniDetune = "voice.uniDetune";
inline constexpr const char* voiceUniSpread = "voice.uniSpread";
inline constexpr const char* glideMode = "glide.mode";
inline constexpr const char* glideTime = "glide.time";
inline constexpr const char* glideType = "glide.type";
inline constexpr const char* glideSpread = "glide.spread";
inline constexpr const char* voiceBendUp = "voice.bendUp";
inline constexpr const char* voiceBendDown = "voice.bendDown";
inline constexpr const char* masterOctave = "master.octave";

// Oscillators
inline constexpr const char* osc1Wave = "osc1.wave";
inline constexpr const char* osc1Shape = "osc1.shape";
inline constexpr const char* osc1Pw = "osc1.pw";
inline constexpr const char* osc2Wave = "osc2.wave";
inline constexpr const char* osc2Shape = "osc2.shape";
inline constexpr const char* osc2Pw = "osc2.pw";
inline constexpr const char* osc2Octave = "osc2.octave";
inline constexpr const char* osc2Semi = "osc2.semi";
inline constexpr const char* osc2Fine = "osc2.fine";
inline constexpr const char* osc2Sync = "osc2.sync";

// Mixer
inline constexpr const char* mixBalance = "mix.balance";
inline constexpr const char* mixRing = "mix.ring";
inline constexpr const char* mixNoise = "mix.noise";
inline constexpr const char* mixNoiseType = "mix.noiseType";

// Filter
inline constexpr const char* fltMode = "flt.mode";
inline constexpr const char* fltCutoff = "flt.cutoff";
inline constexpr const char* fltRes = "flt.res";
inline constexpr const char* fltSep = "flt.sep";
inline constexpr const char* fltDrive = "flt.drive";
inline constexpr const char* fltKeytrack = "flt.keytrack";
inline constexpr const char* fltEnvAmt = "flt.envAmt";
inline constexpr const char* fltLfoAmt = "flt.lfoAmt";
inline constexpr const char* fltLfoSrc = "flt.lfoSrc";

// Filter envelope
inline constexpr const char* fenvDelay = "fenv.delay";
inline constexpr const char* fenvAttack = "fenv.attack";
inline constexpr const char* fenvDecay = "fenv.decay";
inline constexpr const char* fenvSustain = "fenv.sustain";
inline constexpr const char* fenvRelease = "fenv.release";
inline constexpr const char* fenvRepeat = "fenv.repeat";
inline constexpr const char* fenvRepeatRate = "fenv.repeatRate";
inline constexpr const char* fenvRepeatSync = "fenv.repeatSync";
inline constexpr const char* fenvRepeatDiv = "fenv.repeatDiv";
inline constexpr const char* fenvToPitch = "fenv.toPitch";

// Amp envelope
inline constexpr const char* aenvAttack = "aenv.attack";
inline constexpr const char* aenvDecay = "aenv.decay";
inline constexpr const char* aenvSustain = "aenv.sustain";
inline constexpr const char* aenvRelease = "aenv.release";

// Mod envelope
inline constexpr const char* menvAttack = "menv.attack";
inline constexpr const char* menvDecay = "menv.decay";
inline constexpr const char* menvMode = "menv.mode";

// Velocity
inline constexpr const char* velEnvAmt = "vel.envAmt";
inline constexpr const char* velAttack = "vel.attack";
inline constexpr const char* velRelease = "vel.release";
inline constexpr const char* velAmp = "vel.amp";

// Arp / chord / tempo
inline constexpr const char* arpOn = "arp.on";
inline constexpr const char* arpMode = "arp.mode";
inline constexpr const char* arpOctaves = "arp.octaves";
inline constexpr const char* arpRate = "arp.rate";
inline constexpr const char* arpSync = "arp.sync";
inline constexpr const char* arpDiv = "arp.div";
inline constexpr const char* arpGate = "arp.gate";
inline constexpr const char* arpLatch = "arp.latch";
inline constexpr const char* arpSwing = "arp.swing";
inline constexpr const char* chordOn = "chord.on";
inline constexpr const char* tempoInternal = "tempo.internal";

// Chorus
inline constexpr const char* chorusOn = "chorus.on";
inline constexpr const char* chorusMode = "chorus.mode";
inline constexpr const char* chorusRate = "chorus.rate";
inline constexpr const char* chorusDepth = "chorus.depth";
inline constexpr const char* chorusMix = "chorus.mix";

// Delay
inline constexpr const char* delayOn = "delay.on";
inline constexpr const char* delayTimeL = "delay.timeL";
inline constexpr const char* delayTimeR = "delay.timeR";
inline constexpr const char* delaySync = "delay.sync";
inline constexpr const char* delayDivL = "delay.divL";
inline constexpr const char* delayDivR = "delay.divR";
inline constexpr const char* delayFeedback = "delay.feedback";
inline constexpr const char* delayPingpong = "delay.pingpong";
inline constexpr const char* delayLowpass = "delay.lowpass";
inline constexpr const char* delayHighpass = "delay.highpass";
inline constexpr const char* delayDuck = "delay.duck";
inline constexpr const char* delayMix = "delay.mix";

// Reverb
inline constexpr const char* reverbOn = "reverb.on";
inline constexpr const char* reverbSize = "reverb.size";
inline constexpr const char* reverbDecay = "reverb.decay";
inline constexpr const char* reverbPredelay = "reverb.predelay";
inline constexpr const char* reverbDamping = "reverb.damping";
inline constexpr const char* reverbMod = "reverb.mod";
inline constexpr const char* reverbMix = "reverb.mix";

// Output
inline constexpr const char* outVolume = "out.volume";
inline constexpr const char* outPanMode = "out.panMode";

// Indexed families (1-based indices)

/** "lfoN.field", N = 1..2 (fields: wave, rate, sync, div, fade, retrig, poly, toPitch). */
inline std::string lfo(int n, const char* field) { return "lfo" + std::to_string(n) + "." + field; }

/** "modS.field", S = 1..8 (fields: src, dst, amt). */
inline std::string mod(int slot, const char* field) { return "mod" + std::to_string(slot) + "." + field; }

/** "macroM", M = 1..4. */
inline std::string macro(int m) { return "macro" + std::to_string(m); }

/** "macroM.dstK", K = 1..4. */
inline std::string macroDst(int m, int k) { return macro(m) + ".dst" + std::to_string(k); }

/** "macroM.amtK", K = 1..4. */
inline std::string macroAmt(int m, int k) { return macro(m) + ".amt" + std::to_string(k); }
} // namespace pid

/** Builds the full, frozen parameter layout (kParameterCount parameters). */
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

} // namespace racso
