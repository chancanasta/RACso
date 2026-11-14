#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace racso
{
enum class SectionId
{
    Header,
    Osc1,
    Osc2,
    Mix,
    Filter,
    Envelopes,
    Lfo,
    ArpChord,
    VoiceGlide,
    ModMatrix,
    Fx,
    Macros,
    Master,
    Keyboard
};

// The panel is laid out once at a reference size and scaled as a whole (design spec 7.2):
//   end cheeks | header (wordmark, LCD, buttons)                               | end cheeks
//              | OSC 1 | OSC 2 | MIX | FILTER | ENVELOPES                      |
//              | LFO 1/2 | ARP / CHORD | VOICE / GLIDE | MOD MATRIX | FX       |
//              | MACROS                                      | MASTER           |
//              | wheels + keyboard                                              |
struct PanelLayout
{
    static constexpr int refW = 1200, refH = 700;
    static constexpr int cheekW = 22;   // moulded end panels, left and right
    static constexpr int margin = 34;   // face content inset from the window edge (x)
    static constexpr int gap = 8;       // between sections

    // Reference-coordinate rectangle of a section (all inside refW x refH, pairwise disjoint).
    static juce::Rectangle<int> section(SectionId);
    // Uniform scale that fits the reference panel into w x h (the smaller of the two ratios).
    static float scaleFor(int w, int h);

    static juce::String title(SectionId);   // "OSC 1" ... (empty for Header)
    static juce::Colour accent(SectionId);
};

inline constexpr SectionId kFramedSections[] = { SectionId::Osc1,      SectionId::Osc2,     SectionId::Mix,
                                                 SectionId::Filter,    SectionId::Envelopes, SectionId::Lfo,
                                                 SectionId::ArpChord,  SectionId::VoiceGlide, SectionId::ModMatrix,
                                                 SectionId::Fx,        SectionId::Macros,   SectionId::Master,
                                                 SectionId::Keyboard };
} // namespace racso
