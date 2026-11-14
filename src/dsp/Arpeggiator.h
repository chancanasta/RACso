#pragma once

#include "dsp/Choices.h"
#include "dsp/Tempo.h"

namespace racso
{
// Arpeggiator settings (arp.* parameters). Plain data; the arpeggiator itself arrives in Task 10.
struct ArpParams
{
    bool on = false;
    ArpMode mode = ArpMode::Up;
    int octaves = 1;
    float rateHz = 6.0f; // free rate (sync off)
    bool sync = true;
    Division div = Division::Div1_16;
    float gate = 0.6f;  // 0.05..1 of the step
    bool latch = false;
    float swing = 0.0f; // 0..0.75
};
} // namespace racso
