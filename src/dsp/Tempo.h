#pragma once

#include <juce_core/juce_core.h>

namespace racso
{

/** Tempo-sync note divisions, ordered by ascending length. T = triplet, D = dotted. */
enum class Division
{
    Div1_32T, Div1_32, Div1_16T, Div1_32D, Div1_16, Div1_8T, Div1_16D, Div1_8, Div1_4T, Div1_8D,
    Div1_4, Div1_2T, Div1_4D, Div1_2, Div1_2D, Bars1, Bars2, Bars4, Bars8, Count
};

/** Length of a division in quarter-note beats. */
inline double divisionBeats(Division d)
{
    static constexpr double beats[] = {
        0.125 * 2.0 / 3.0, 0.125, 0.25 * 2.0 / 3.0, 0.125 * 1.5, 0.25, 0.5 * 2.0 / 3.0, 0.25 * 1.5,
        0.5, 1.0 * 2.0 / 3.0, 0.5 * 1.5, 1.0, 2.0 * 2.0 / 3.0, 1.0 * 1.5, 2.0, 2.0 * 1.5,
        4.0, 8.0, 16.0, 32.0
    };
    static_assert(sizeof(beats) / sizeof(beats[0]) == static_cast<size_t>(Division::Count));
    return beats[static_cast<size_t>(d)];
}

inline juce::StringArray divisionNames()
{
    return { "1/32T", "1/32", "1/16T", "1/32D", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D",
             "1/4", "1/2T", "1/4D", "1/2", "1/2D", "1 bar", "2 bars", "4 bars", "8 bars" };
}

} // namespace racso
