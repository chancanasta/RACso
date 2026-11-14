#include <catch2/catch_test_macros.hpp>

#include "dsp/Engine.h"

TEST_CASE("engine stub outputs silence")
{
    racso::Engine engine;
    engine.prepare(48000.0, 512);

    juce::AudioBuffer<float> buffer(2, 512);
    for (int ch = 0; ch < 2; ++ch)
        juce::FloatVectorOperations::fill(buffer.getWritePointer(ch), 1.0f, 512);

    juce::MidiBuffer midi;
    engine.process(buffer, midi);

    REQUIRE(buffer.getMagnitude(0, 512) == 0.0f);
}
