#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace racso
{

class RacsoProcessor;

/** Placeholder editor: dark face with the product name. */
class RacsoEditor final : public juce::AudioProcessorEditor
{
public:
    explicit RacsoEditor(RacsoProcessor& processor);

    void paint(juce::Graphics& g) override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RacsoEditor)
};

} // namespace racso
