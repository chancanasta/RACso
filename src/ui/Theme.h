#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// RACso's visual constants (Global Constraints colours) and embedded fonts.
namespace racso::theme
{
// Panel
inline const juce::Colour face { 0xff121212 };
inline const juce::Colour sectionBg { 0xff1c1c1c };
inline const juce::Colour lcdBg { 0xff1f2a12 };
inline const juce::Colour lcdText { 0xff9fe05a };

// Section accents
inline const juce::Colour osc { 0xff4fb3ff };
inline const juce::Colour filter { 0xffffcc33 };
inline const juce::Colour env { 0xffff6a4a };
inline const juce::Colour lfo { 0xff7ddc6a };
inline const juce::Colour fx { 0xffc48bff };
inline const juce::Colour neutral { 0xffbfc3c8 }; // Mix / Voice / Mod / Macros / Keyboard

// Derived chrome (not part of the constraint palette; greys only)
inline const juce::Colour sectionEdge { 0xff2a2a2a };
inline const juce::Colour cheekLight { 0xff2c2c2e };
inline const juce::Colour cheekDark { 0xff0c0c0d };
inline const juce::Colour textMain { 0xffd8dadd };
inline const juce::Colour textDim { 0xff8a8f95 };
inline const juce::Colour buttonBg { 0xff232323 };
inline const juce::Colour buttonEdge { 0xff3a3a3a };

// Fonts. The typefaces are created once per JUCE GUI session (a DeletedAtShutdown holder).
juce::Typeface::Ptr wordmarkTypeface(); // Righteous
juce::Typeface::Ptr uiTypeface();       // Varela Round
juce::Font wordmark(float height);
juce::Font ui(float height);
juce::Font mono(float height); // LCD: the platform monospace face
} // namespace racso::theme
