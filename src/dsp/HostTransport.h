#pragma once

namespace racso
{
// Transport state handed to the engine once per block (filled from the host's play head).
struct HostTransport
{
    bool playing = false;
    double bpm = 0.0; // the host's tempo; <= 0: the host reports none (the engine uses tempo.internal)
    double ppqPosition = 0.0;
};
} // namespace racso
