#include "ui/PanelLayout.h"

#include "ui/Theme.h"

namespace racso
{
namespace
{
// Vertical bands (reference pixels).
constexpr int headerY = 8, headerH = 52;
constexpr int row1Y = headerY + headerH + PanelLayout::gap, row1H = 176;
constexpr int row2Y = row1Y + row1H + PanelLayout::gap, row2H = 196;
constexpr int macroY = row2Y + row2H + PanelLayout::gap, macroH = 90;
constexpr int keysY = macroY + macroH + PanelLayout::gap;
constexpr int keysH = PanelLayout::refH - 8 - keysY;

constexpr int contentW = PanelLayout::refW - 2 * PanelLayout::margin; // 1132

// Section widths per row; the last section of a row takes the remainder.
constexpr int oscW = 180, osc2W = 250, mixW = 118, filterW = 280;
constexpr int lfoW = 170, arpW = 212, voiceW = 218, modW = 140;
constexpr int masterW = 320;

juce::Rectangle<int> rowSlot(int y, int h, int x, int w) { return { PanelLayout::margin + x, y, w, h }; }
} // namespace

juce::Rectangle<int> PanelLayout::section(SectionId id)
{
    constexpr int g = gap;
    switch (id)
    {
        case SectionId::Header:     return rowSlot(headerY, headerH, 0, contentW);

        case SectionId::Osc1:       return rowSlot(row1Y, row1H, 0, oscW);
        case SectionId::Osc2:       return rowSlot(row1Y, row1H, oscW + g, osc2W);
        case SectionId::Mix:        return rowSlot(row1Y, row1H, oscW + osc2W + 2 * g, mixW);
        case SectionId::Filter:     return rowSlot(row1Y, row1H, oscW + osc2W + mixW + 3 * g, filterW);
        case SectionId::Envelopes:
        {
            constexpr int x = oscW + osc2W + mixW + filterW + 4 * g;
            return rowSlot(row1Y, row1H, x, contentW - x);
        }

        case SectionId::Lfo:        return rowSlot(row2Y, row2H, 0, lfoW);
        case SectionId::ArpChord:   return rowSlot(row2Y, row2H, lfoW + g, arpW);
        case SectionId::VoiceGlide: return rowSlot(row2Y, row2H, lfoW + arpW + 2 * g, voiceW);
        case SectionId::ModMatrix:  return rowSlot(row2Y, row2H, lfoW + arpW + voiceW + 3 * g, modW);
        case SectionId::Fx:
        {
            constexpr int x = lfoW + arpW + voiceW + modW + 4 * g;
            return rowSlot(row2Y, row2H, x, contentW - x);
        }

        case SectionId::Macros:     return rowSlot(macroY, macroH, 0, contentW - masterW - g);
        case SectionId::Master:     return rowSlot(macroY, macroH, contentW - masterW, masterW);
        case SectionId::Keyboard:   return rowSlot(keysY, keysH, 0, contentW);
    }
    jassertfalse;
    return {};
}

float PanelLayout::scaleFor(int w, int h)
{
    return juce::jmin(static_cast<float>(w) / static_cast<float>(refW), static_cast<float>(h) / static_cast<float>(refH));
}

juce::String PanelLayout::title(SectionId id)
{
    switch (id)
    {
        case SectionId::Header:     return {};
        case SectionId::Osc1:       return "OSC 1";
        case SectionId::Osc2:       return "OSC 2";
        case SectionId::Mix:        return "MIX";
        case SectionId::Filter:     return "FILTER";
        case SectionId::Envelopes:  return "ENVELOPES";
        case SectionId::Lfo:        return "LFO 1/2";
        case SectionId::ArpChord:   return "ARP / CHORD";
        case SectionId::VoiceGlide: return "VOICE / GLIDE";
        case SectionId::ModMatrix:  return "MOD MATRIX";
        case SectionId::Fx:         return "FX";
        case SectionId::Macros:     return "MACROS";
        case SectionId::Master:     return "MASTER";
        case SectionId::Keyboard:   return "KEYBOARD";
    }
    return {};
}

juce::Colour PanelLayout::accent(SectionId id)
{
    switch (id)
    {
        case SectionId::Osc1:
        case SectionId::Osc2:       return theme::osc;
        case SectionId::Filter:     return theme::filter;
        case SectionId::Envelopes:  return theme::env;
        case SectionId::Lfo:
        case SectionId::ArpChord:   return theme::lfo;
        case SectionId::Fx:         return theme::fx;
        case SectionId::Header:
        case SectionId::Mix:
        case SectionId::VoiceGlide:
        case SectionId::ModMatrix:
        case SectionId::Macros:
        case SectionId::Master:
        case SectionId::Keyboard:   return theme::neutral;
    }
    return theme::neutral;
}
} // namespace racso
