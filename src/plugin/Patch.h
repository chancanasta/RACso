#pragma once

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/WaveBank.h"

namespace racso
{
class ChordMemory;

// A RACso patch: every parameter (denormalised, by ID), the eight custom wave recipes and the
// chord memory.
//
// File format (.racso, UTF-8 XML):
//   <RACsoPatch version="1" name="" category="" author="">
//     <Params><P id="flt.cutoff" v="1234.5"/>...</Params>
//     <Waves><W slot="1" h="...32 space-separated values..."/>...</Waves>   (slots 1..8)
//     <Chord i="0 4 7"/>
//   </RACsoPatch>
// Floats are written with the shortest representation that round-trips exactly (std::to_chars)
// and parsed locale-independently (std::from_chars).
struct Patch
{
    juce::String name, category, author;
    int formatVersion = 1;
    std::map<juce::String, float> params; // denormalised values by parameter ID
    std::array<std::array<float, 32>, 8> customHarmonics = WaveBank::defaultCustomHarmonics();
    std::vector<int> chordIntervals;
};

inline constexpr int kPatchFormatVersion = 1;

// Patch categories, in browser order. Anything else read from a file becomes "User".
inline const juce::StringArray& patchCategories()
{
    static const juce::StringArray c { "Bass", "Lead", "Pad", "Keys", "Arp", "FX", "User" };
    return c;
}

std::unique_ptr<juce::XmlElement> patchToXml(const Patch&);

// Never throws. Returns nullopt for a wrong root element or an invalid version attribute.
// version > kPatchFormatVersion: known parameters are loaded and `warning` is set. Unknown
// parameter IDs and unparsable / non-finite values are skipped; missing parameters are simply
// absent (applyPatch() resets them to their defaults); missing wave slots keep the default
// recipes; harmonics go through limitHarmonicPeak (negatives -> 0, a row whose peak exceeds 1 is
// scaled to a peak of 1: same sound, since tables are peak-normalised); at most 8 chord
// intervals are kept, each 0..127.
std::optional<Patch> patchFromXml(const juce::XmlElement&, juce::String& warning);

// Any non-audio thread. Reads the APVTS, the live wave recipes and a copy of the chord memory.
Patch capturePatch(const juce::AudioProcessorValueTreeState&, const WaveBank&, const ChordMemory&,
                   juce::String name, juce::String category);

// Any non-audio thread (see RacsoProcessor::applyPatch for the version that also fades the voices
// out). Builds new custom tables if the recipes differ, then calls `beforeChange` (the processor
// requests the engine fade there), sets every parameter with setValueNotifyingHost (parameters
// absent from the patch go to their defaults), stages the tables on the bank (WaveBank::stageCustom:
// they go live when the engine's audio thread commits them, after its fade) and sets the chord
// memory.
void applyPatch(const Patch&, juce::AudioProcessorValueTreeState&, WaveBank&, ChordMemory&,
                const std::function<void()>& beforeChange = {});
} // namespace racso
