#pragma once

#include <cstdint>
#include <functional>
#include <map>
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
//
// QWERTY play (Task 17): A W S E D F T G Y H U J K O L P ; play C4..E5 (note 60 = C4), Z / X shift
// that range an octave down / up (its base C stays within C1..C7) and C / V step the velocity
// through 40 / 64 / 100 / 127. Notes go through the same MidiKeyboardState as the mouse, so they
// reach the engine through the UI MIDI queue. Key repeat is ignored and losing keyboard focus
// releases every QWERTY note. In the standalone app the strip takes keyboard focus (at start and
// whenever nothing else holds it); inside a plug-in it never asks for focus, so the host keeps its keys.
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

    // QWERTY handlers (also driven directly by tests). qwertyKeyDown returns true when `key` is one
    // of the keys above (it is consumed, also when it is a repeat); a held key is only acted on once
    // until qwertyKeyUp. The note a key started is the note it releases, even after an octave shift.
    static constexpr int kQwertyDefaultBase = 60, kQwertyMinBase = 24, kQwertyMaxBase = 96;
    static constexpr int kQwertyVelocities[] = { 40, 64, 100, 127 };
    bool qwertyKeyDown(juce::juce_wchar key);
    void qwertyKeyUp(juce::juce_wchar key);
    void releaseQwertyNotes();
    int qwertyBaseNote() const noexcept { return qwertyBase_; } // the note the A key plays
    int qwertyVelocity() const noexcept { return kQwertyVelocities[qwertyVelocityIndex_]; }

    bool keyPressed(const juce::KeyPress&) override;
    bool keyStateChanged(bool isKeyDown) override;
    // Whether a key (character / key code) is physically down right now; ignores Shift / Ctrl / Alt.
    // Defaults to juce::KeyPress::isKeyCurrentlyDown; tests replace it.
    std::function<bool(int keyCode)> keyIsDown = [](int keyCode) { return juce::KeyPress::isKeyCurrentlyDown(keyCode); };
    void focusLost(FocusChangeType) override;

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
    int qwertyBase_ = kQwertyDefaultBase;
    int qwertyVelocityIndex_ = 2;
    std::map<juce::juce_wchar, int> qwertyHeld_; // held key -> note it started (-1: octave / velocity key)
    uint32_t lastHostSerial_ = 0;
};
} // namespace racso
