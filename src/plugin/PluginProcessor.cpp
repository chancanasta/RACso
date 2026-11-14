#include "PluginProcessor.h"

namespace racso
{

RacsoProcessor::RacsoProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "RACso", createLayout()),
      snapshot_(apvts)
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

    HostTransport transport;
    if (auto* host = getPlayHead())
    {
        if (const auto pos = host->getPosition())
        {
            transport.playing = pos->getIsPlaying();
            if (const auto bpm = pos->getBpm())
                transport.bpm = *bpm;
            if (const auto ppq = pos->getPpqPosition())
                transport.ppqPosition = *ppq;
        }
    }

    snapshot_.read(apvts);
    engine_.process(buffer, midi, snapshot_, transport);
}

juce::AudioProcessorEditor* RacsoProcessor::createEditor()
{
    // Temporary until the custom UI lands: JUCE's generic parameter editor.
    return new juce::GenericAudioProcessorEditor(*this);
}

} // namespace racso

// JUCE plugin entry point (must live in the global namespace).
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new racso::RacsoProcessor();
}
