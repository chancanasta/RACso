#include <catch2/catch_test_macros.hpp>

#include "TestProcessor.h"
#include "dsp/Engine.h"
#include "dsp/ParamSnapshot.h"

TEST_CASE("engine outputs silence without midi")
{
    racso::test::TestProcessor proc;
    racso::ParamSnapshot snapshot(proc.apvts);
    racso::Engine engine;
    engine.prepare(48000.0, 512);

    juce::AudioBuffer<float> buffer(2, 512);
    for (int ch = 0; ch < 2; ++ch)
        juce::FloatVectorOperations::fill(buffer.getWritePointer(ch), 1.0f, 512);

    juce::MidiBuffer midi;
    engine.process(buffer, midi, snapshot, {});

    REQUIRE(buffer.getMagnitude(0, 512) == 0.0f);
}
