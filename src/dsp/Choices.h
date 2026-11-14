#pragma once

#include "dsp/Tempo.h"

namespace racso
{

// Enum order is the choice-parameter index order and is part of the frozen parameter table.
enum class Waveform { Saw, Pulse, Triangle, Sine, Custom1, Custom2, Custom3, Custom4, Custom5, Custom6, Custom7, Custom8, Count };
enum class PlayMode { Poly, Mono, Duo, Count };
enum class GlideMode { Off, Always, Legato, Count };
enum class GlideType { Time, Rate, Count };
enum class NoiseType { White, Pink, Count };
enum class FilterMode { LP24, HP24, BP, Notch, LP12, Count };
enum class LfoWave { Sine, Triangle, SawUp, SawDown, Square, SampleHold, SmoothRandom, Count };
enum class ArpMode { Up, Down, UpDown, Order, Random, Count };
enum class ChorusMode { Two, Four, Count };
enum class PanMode { Centre, Alternate, Spread, Count };
enum class ModEnvMode { AD, AR, Count };

enum class ModSrc
{
    None, Lfo1, Lfo2, FiltEnv, AmpEnv, ModEnv, Velocity, KeyPitch, ModWheel, Aftertouch,
    Expression, PitchBend, Macro1, Macro2, Macro3, Macro4, RandomPerNote, Count
};

enum class ModDst
{
    None, Osc1Pitch, Osc2Pitch, Osc1Shape, Osc2Shape, Osc1PW, Osc2PW, OscMix, RingLevel,
    NoiseLevel, Cutoff, Resonance, Separation, Drive, AmpLevel, Pan, Lfo1Rate, Lfo2Rate,
    EnvRepeatRate, ChorusMix, DelayMix, ReverbMix, Count
};

} // namespace racso
