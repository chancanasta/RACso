#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace racso
{

RacsoProcessor::RacsoProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "RACso", createLayout())
{
}

void RacsoProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine_.prepare(sampleRate, samplesPerBlock);
}

bool RacsoProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void RacsoProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    engine_.process(buffer, midi);
}

juce::AudioProcessorEditor* RacsoProcessor::createEditor()
{
    return new RacsoEditor(*this);
}

} // namespace racso

// JUCE plugin entry point (must live in the global namespace).
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new racso::RacsoProcessor();
}
