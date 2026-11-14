#pragma once

#include <cstdint>
#include <memory>

#include <juce_audio_utils/juce_audio_utils.h>

#include "ui/sections/SectionBase.h"
#include "ui/widgets/Wheel.h"

namespace racso
{
class RacsoProcessor;

// KEYBOARD: pitch and mod wheels plus a restyled juce::MidiKeyboardComponent (five octaves, shifted
// an octave at a time with the arrow buttons at either end) playing the processor's keyboard state. The wheels send pitch
// bend / CC 1 through the processor's lock-free UI MIDI queue, and follow pitch bend / CC 1 arriving
// from the host (polled at 30 Hz) while they are not being dragged.
class KeyboardStrip final : public SectionBase, private juce::Timer
{
public:
    static constexpr int kVisibleOctaves = 5;
    static constexpr int kLowestVisibleKey = 36; // MIDI 36 ("C1", middle C = C3 as in JUCE)

    explicit KeyboardStrip(RacsoProcessor&);
    ~KeyboardStrip() override;

    Wheel& pitchWheel() noexcept { return pitch_; }
    Wheel& modWheel() noexcept { return mod_; }
    juce::MidiKeyboardComponent& keys() noexcept;
    int lowestKey() const noexcept { return lowestKey_; }
    void shiftOctave(int delta); // moves the five visible octaves (clamped to the MIDI range)

    void paint(juce::Graphics&) override;

private:
    class Keys;
    class OctaveButton;
    void layoutContent() override;
    void timerCallback() override;

    RacsoProcessor& proc_;
    Wheel pitch_ { Wheel::Kind::Pitch }, mod_ { Wheel::Kind::Mod };
    std::unique_ptr<Keys> keys_;
    std::unique_ptr<OctaveButton> down_, up_;
    int lowestKey_ = kLowestVisibleKey;
    uint32_t lastHostSerial_ = 0;
};
} // namespace racso
