#include <mutex>

#include "PluginEditor.h"
#include "PluginProcessor.h"

// JUCE plugin entry point (must live in the global namespace). Installs the RACso editor factory
// (racso_plugin_core does not depend on the UI library) once per process: hosts may create
// processors on several threads, and reassigning the std::function while another instance calls it
// would be a data race.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    static std::once_flag factoryInstalled;
    std::call_once(factoryInstalled, []
    {
        racso::RacsoProcessor::editorFactory = [](racso::RacsoProcessor& p) -> juce::AudioProcessorEditor*
        { return new racso::RacsoEditor(p); };
    });
    return new racso::RacsoProcessor();
}
