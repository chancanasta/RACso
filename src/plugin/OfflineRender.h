#pragma once

#include <cmath>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

namespace racso
{
class RacsoProcessor;

// Offline rendering through a headless RacsoProcessor (render tool, preset tests, benchmark).
// Never used on a real-time audio thread.
struct RenderOptions
{
    std::vector<int> notes { 60, 64, 67 }; // MIDI notes pressed together at t = 0
    double seconds = 3.0;                  // rendered length (after the pre-roll)
    double sampleRate = 48000.0;
    int blockSize = 256;
    float velocity = 0.8f;
    double holdFraction = 0.75; // notes are released at holdFraction * seconds (the rest is the tail)
    double prerollSeconds = 0.1; // silent blocks first, so a just-loaded patch's fade and smoothing settle
};

struct RenderStats
{
    float peak = 0.0f;             // largest |sample| of the output (both channels)
    float preLimiterPeak = 0.0f;   // largest |sample| just before the safety limiter
    double dcL = 0.0, dcR = 0.0;   // mean of each channel
    int nonFinite = 0;             // NaN / Inf samples
    double medianBlockMs = 0.0, maxBlockMs = 0.0;
    int slowBlocks = 0;            // blocks without MIDI that took more than 5x the median (denormal suspicion)
    double processSeconds = 0.0;   // wall-clock time spent in processBlock (excluding the pre-roll)

    static float toDb(float x) { return x > 0.0f ? 20.0f * std::log10(x) : -200.0f; }
    float peakDb() const { return toDb(peak); }
    float preLimiterPeakDb() const { return toDb(preLimiterPeak); }
    bool limiterEngaged() const;   // the pre-limiter peak crossed the limiter threshold
    // The render tool's pass rule: finite, |DC| <= 0.01 on both channels, peak <= 0 dBFS.
    bool clean() const { return nonFinite == 0 && std::abs(dcL) <= 0.01 && std::abs(dcR) <= 0.01 && peak <= 1.0f; }
};

// Prepares `proc` for opts.sampleRate / opts.blockSize, renders the pre-roll, presses opts.notes,
// releases them at holdFraction and renders opts.seconds of audio. The result goes to `out`
// (2 channels) when given. Load the patch before calling.
RenderStats renderNotes(RacsoProcessor& proc, const RenderOptions& opts, juce::AudioBuffer<float>* out = nullptr);

// 24-bit stereo WAV. False if the file cannot be written.
bool writeWav(const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate);
} // namespace racso
