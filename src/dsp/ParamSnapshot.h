#pragma once

#include <array>
#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/Arpeggiator.h"
#include "dsp/ModMatrix.h"
#include "dsp/Tempo.h"
#include "dsp/Voice.h"
#include "dsp/VoiceManager.h"
#include "dsp/fx/FxParams.h"

namespace racso
{
// Plain copy of every parameter, read once per audio block. The std::atomic<float>* pointers are
// resolved in the constructor (message thread); read() is lock- and allocation-free and stores
// denormalised values. Tempo-synced rates cannot be resolved here (they need the host tempo), so
// the raw sync settings are kept alongside and the engine resolves them.
struct ParamSnapshot
{
    explicit ParamSnapshot(const juce::AudioProcessorValueTreeState& apvts);

    VoiceConfig voice;
    VoiceParams vp; // matrix / globalSrc / bend are filled by the engine
    std::array<ModSlot, 8> slots{};
    std::array<MacroAssign, 16> macros{};
    std::array<float, 4> macroValues{};
    ArpParams arp;
    bool chordOn = false;
    float tempoInternal = 120.0f;
    FxParams fx;
    float outGainLinear = 0.5f;

    // Resolved by the engine (need the host tempo / pitch-bend state).
    float lfoRateHz[2] = { 4.0f, 4.0f };
    bool lfoSync[2] = { false, false };
    Division lfoDiv[2] = { Division::Div1_4, Division::Div1_4 };
    float fenvRepeatRateHz = 2.0f;
    bool fenvRepeatSync = false;
    Division fenvRepeatDiv = Division::Div1_8;
    int bendUp = 2, bendDown = 2;
    int masterOctave = 0;

    void read(const juce::AudioProcessorValueTreeState& apvts) noexcept;

private:
    using P = std::atomic<float>*;

    struct Ptrs
    {
        P voiceMode, voicePoly, voiceLegato, voiceUnison, voiceUniDetune, voiceUniSpread, glideMode, glideTime,
            glideType, glideSpread, bendUp, bendDown, masterOctave;
        P osc1Wave, osc1Shape, osc1Pw, osc2Wave, osc2Shape, osc2Pw, osc2Octave, osc2Semi, osc2Fine, osc2Sync;
        P mixBalance, mixRing, mixNoise, mixNoiseType;
        P fltMode, fltCutoff, fltRes, fltSep, fltDrive, fltKeytrack, fltEnvAmt, fltLfoAmt, fltLfoSrc;
        P fenvDelay, fenvAttack, fenvDecay, fenvSustain, fenvRelease, fenvRepeat, fenvRepeatRate, fenvRepeatSync,
            fenvRepeatDiv, fenvToPitch;
        P aenvAttack, aenvDecay, aenvSustain, aenvRelease;
        P menvAttack, menvDecay, menvMode;
        P velEnvAmt, velAttack, velRelease, velAmp;
        P lfoWave[2], lfoRate[2], lfoSync[2], lfoDiv[2], lfoFade[2], lfoRetrig[2], lfoPoly[2], lfoToPitch[2];
        P modSrc[8], modDst[8], modAmt[8];
        P macro[4], macroDst[16], macroAmt[16];
        P arpOn, arpMode, arpOctaves, arpRate, arpSync, arpDiv, arpGate, arpLatch, arpSwing, chordOn, tempoInternal;
        P chorusOn, chorusMode, chorusRate, chorusDepth, chorusMix;
        P delayOn, delayTimeL, delayTimeR, delaySync, delayDivL, delayDivR, delayFeedback, delayPingpong,
            delayLowpass, delayHighpass, delayDuck, delayMix;
        P reverbOn, reverbSize, reverbDecay, reverbPredelay, reverbDamping, reverbMod, reverbMix;
        P outVolume, outPanMode;
    };

    Ptrs p_{};
};
} // namespace racso
