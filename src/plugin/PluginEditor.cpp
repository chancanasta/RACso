#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace racso
{

RacsoEditor::RacsoEditor(RacsoProcessor& processor) : AudioProcessorEditor(processor)
{
    setSize(640, 360);
}

void RacsoEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff121212));
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(32.0f));
    g.drawText("RACso", getLocalBounds(), juce::Justification::centred);
}

} // namespace racso
