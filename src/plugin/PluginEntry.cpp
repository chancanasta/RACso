#include "PluginEditor.h"
#include "PluginProcessor.h"

// JUCE plugin entry point (must live in the global namespace). Installs the RACso editor factory
// (racso_plugin_core does not depend on the UI library).
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    racso::RacsoProcessor::editorFactory = [](racso::RacsoProcessor& p) -> juce::AudioProcessorEditor*
    { return new racso::RacsoEditor(p); };
    return new racso::RacsoProcessor();
}
