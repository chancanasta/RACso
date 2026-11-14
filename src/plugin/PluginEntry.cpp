#include "PluginProcessor.h"

// JUCE plugin entry point (must live in the global namespace).
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new racso::RacsoProcessor();
}
