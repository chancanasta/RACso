#pragma once

#include "dsp/Choices.h"
#include "dsp/Tempo.h"

namespace racso
{
// Effect settings mirroring the chorus.* / delay.* / reverb.* parameters. Plain data; the
// effects themselves arrive in Task 11. Times are in seconds.
struct ChorusParams
{
    bool on = true;
    ChorusMode mode = ChorusMode::Two;
    float rateHz = 0.6f;
    float depth = 0.5f; // 0..1
    float mix = 0.35f;  // 0..1
};

struct DelayParams
{
    bool on = false;
    float timeL = 0.375f, timeR = 0.5f; // seconds (sync off)
    bool sync = true;
    Division divL = Division::Div1_8D, divR = Division::Div1_4;
    float feedback = 0.35f; // 0..0.95
    bool pingpong = false;
    float lowpassHz = 8000.0f, highpassHz = 120.0f;
    float duck = 0.0f; // 0..1
    float mix = 0.25f; // 0..1
};

struct ReverbParams
{
    bool on = false;
    float size = 0.6f;      // 0..1
    float decay = 2.5f;     // seconds
    float predelay = 0.02f; // seconds
    float damping = 0.4f;   // 0..1
    float mod = 0.3f;       // 0..1
    float mix = 0.2f;       // 0..1
};

struct FxParams
{
    ChorusParams chorus;
    DelayParams delay;
    ReverbParams reverb;
};
} // namespace racso
