#include "Engine.h"

namespace racso
{

void Engine::prepare(double sampleRate, int maxBlock)
{
    sampleRate_ = sampleRate;
    maxBlock_ = maxBlock;
}

void Engine::process(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi)
{
    juce::ignoreUnused(midi);
    buffer.clear();
}

} // namespace racso
