#pragma once

namespace racso
{
// Transport state handed to the engine once per block (filled from the host's play head).
struct HostTransport
{
    bool playing = false;
    double bpm = 120.0;
    double ppqPosition = 0.0;
};
} // namespace racso
