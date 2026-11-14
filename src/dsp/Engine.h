#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace racso
{

/** Synth engine. Stub for now: renders silence. */
class Engine
{
public:
    void prepare(double sampleRate, int maxBlock);
    void process(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi);

private:
    double sampleRate_ = 44100.0;
    int maxBlock_ = 0;
};

} // namespace racso
