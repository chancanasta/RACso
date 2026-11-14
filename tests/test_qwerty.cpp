// Task 17: QWERTY play on the KEYBOARD strip (headless: the strip is driven through its key
// handlers, never through the OS keyboard).

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "plugin/PluginProcessor.h"
#include "ui/sections/KeyboardStrip.h"

using namespace racso;

namespace
{
struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_qwerty_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File dir;
};

// Records the note events that reach the processor's on-screen keyboard state.
struct NoteLog final : juce::MidiKeyboardState::Listener
{
    struct Event
    {
        bool on;
        int note;
        float velocity;
    };
    void handleNoteOn(juce::MidiKeyboardState*, int, int note, float velocity) override { events.push_back({ true, note, velocity }); }
    void handleNoteOff(juce::MidiKeyboardState*, int, int note, float velocity) override { events.push_back({ false, note, velocity }); }
    int count(bool on) const
    {
        int n = 0;
        for (const auto& e : events)
            n += e.on == on ? 1 : 0;
        return n;
    }
    std::vector<Event> events;
};

bool anyNoteHeld(juce::MidiKeyboardState& s)
{
    for (int n = 0; n < 128; ++n)
        if (s.isNoteOnForChannels(0xFFFF, n))
            return true;
    return false;
}
} // namespace

TEST_CASE("qwerty maps keys and releases on focus loss", "[qwerty]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    KeyboardStrip strip(proc);
    auto& state = proc.keyboardState();

    SECTION("A plays C4 (note 60); X raises the octave so A plays 72")
    {
        CHECK(strip.qwertyBaseNote() == 60);
        CHECK(strip.qwertyKeyDown('a'));
        CHECK(state.isNoteOnForChannels(0xFFFF, 60));
        strip.qwertyKeyUp('a');
        CHECK_FALSE(state.isNoteOnForChannels(0xFFFF, 60));

        CHECK(strip.qwertyKeyDown('x'));
        strip.qwertyKeyUp('x');
        CHECK(strip.qwertyBaseNote() == 72);
        CHECK(strip.qwertyKeyDown('a'));
        CHECK(state.isNoteOnForChannels(0xFFFF, 72));
        CHECK_FALSE(state.isNoteOnForChannels(0xFFFF, 60));
    }

    SECTION("focus loss releases every held QWERTY note")
    {
        strip.qwertyKeyDown('x');
        strip.qwertyKeyUp('x');
        strip.qwertyKeyDown('a');
        strip.qwertyKeyDown('d');
        strip.qwertyKeyDown(';');
        CHECK(state.isNoteOnForChannels(0xFFFF, 72));
        CHECK(state.isNoteOnForChannels(0xFFFF, 76));
        CHECK(state.isNoteOnForChannels(0xFFFF, 88));

        static_cast<juce::Component&>(strip).focusLost(juce::Component::focusChangedDirectly);
        CHECK_FALSE(anyNoteHeld(state));

        // The strip stays usable afterwards.
        CHECK(strip.qwertyKeyDown('a'));
        CHECK(state.isNoteOnForChannels(0xFFFF, 72));
    }
}

TEST_CASE("qwerty key map covers C4 to E5 and ignores everything else", "[qwerty]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    KeyboardStrip strip(proc);
    auto& state = proc.keyboardState();

    const juce::String keys = "awsedftgyhujkolp;";
    for (int i = 0; i < keys.length(); ++i)
    {
        CHECK(strip.qwertyKeyDown(keys[i]));
        CHECK(state.isNoteOnForChannels(0xFFFF, 60 + i));
        strip.qwertyKeyUp(keys[i]);
        CHECK_FALSE(anyNoteHeld(state));
    }
    CHECK(strip.qwertyKeyDown('A')); // upper case (shift / caps lock) maps the same
    CHECK(state.isNoteOnForChannels(0xFFFF, 60));
    strip.qwertyKeyUp('A');

    CHECK_FALSE(strip.qwertyKeyDown('q'));
    CHECK_FALSE(strip.qwertyKeyDown('1'));
    CHECK_FALSE(strip.qwertyKeyDown(' '));
    CHECK_FALSE(anyNoteHeld(state));
}

TEST_CASE("qwerty ignores key repeat and keeps a held note's release on its own pitch", "[qwerty]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    KeyboardStrip strip(proc);
    NoteLog log;
    proc.keyboardState().addListener(&log);

    strip.qwertyKeyDown('a');
    strip.qwertyKeyDown('a'); // auto-repeat
    strip.qwertyKeyDown('a');
    CHECK(log.count(true) == 1);

    strip.qwertyKeyDown('x'); // octave up while A is still held
    strip.qwertyKeyDown('x'); // repeat of X must not shift again
    CHECK(strip.qwertyBaseNote() == 72);
    strip.qwertyKeyUp('a'); // releases the note it started (60), not 72
    CHECK(log.count(false) == 1);
    CHECK(log.events.back().note == 60);
    CHECK_FALSE(anyNoteHeld(proc.keyboardState()));

    proc.keyboardState().removeListener(&log);
}

TEST_CASE("qwerty octave range is C1 to C7 and velocity steps 40/64/100/127", "[qwerty]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    KeyboardStrip strip(proc);
    NoteLog log;
    proc.keyboardState().addListener(&log);

    auto tap = [&](juce::juce_wchar c)
    {
        strip.qwertyKeyDown(c);
        strip.qwertyKeyUp(c);
    };

    for (int i = 0; i < 10; ++i)
        tap('z');
    CHECK(strip.qwertyBaseNote() == 24); // C1
    for (int i = 0; i < 10; ++i)
        tap('x');
    CHECK(strip.qwertyBaseNote() == 96); // C7

    CHECK(strip.qwertyVelocity() == 100);
    tap('v');
    CHECK(strip.qwertyVelocity() == 127);
    tap('v');
    CHECK(strip.qwertyVelocity() == 127);
    tap('c');
    tap('c');
    CHECK(strip.qwertyVelocity() == 64);
    tap('c');
    CHECK(strip.qwertyVelocity() == 40);
    tap('c');
    CHECK(strip.qwertyVelocity() == 40);

    log.events.clear();
    tap('a');
    REQUIRE(log.events.size() == 2);
    CHECK(log.events.front().on);
    CHECK(log.events.front().note == 96);
    CHECK(juce::roundToInt(log.events.front().velocity * 127.0f) == 40);

    // The highest key at the top octave is still a legal MIDI note.
    tap(';');
    REQUIRE(log.events.size() == 4);
    CHECK(log.events[2].note == 112);

    proc.keyboardState().removeListener(&log);
}

TEST_CASE("qwerty works through the key-press handler and consumes mapped keys only", "[qwerty]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    KeyboardStrip strip(proc);

    CHECK(strip.keyPressed(juce::KeyPress('s')));
    CHECK(proc.keyboardState().isNoteOnForChannels(0xFFFF, 62));
    CHECK(strip.keyPressed(juce::KeyPress('s'))); // repeat: consumed, no retrigger
    CHECK_FALSE(strip.keyPressed(juce::KeyPress('s', juce::ModifierKeys::ctrlModifier, 's'))); // Ctrl+S is not ours
    CHECK_FALSE(strip.keyPressed(juce::KeyPress('q')));
    CHECK_FALSE(strip.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    strip.releaseQwertyNotes();
    CHECK_FALSE(anyNoteHeld(proc.keyboardState()));
}

TEST_CASE("the strip only takes keyboard focus in the standalone app", "[qwerty]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    KeyboardStrip strip(proc);
    // Tests (like a plug-in inside a host) are not the standalone app: no focus is requested, so
    // the host keeps its keys.
    CHECK_FALSE(juce::JUCEApplicationBase::isStandaloneApp());
    CHECK_FALSE(strip.getWantsKeyboardFocus());
}

TEST_CASE("qwerty key-up polling releases only keys that are physically up", "[qwerty]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    KeyboardStrip strip(proc);
    auto& state = proc.keyboardState();

    std::vector<int> down; // key codes the fake keyboard reports as physically down
    strip.keyIsDown = [&down](int code) { return std::find(down.begin(), down.end(), code) != down.end(); };

    strip.qwertyKeyDown('a');
    strip.qwertyKeyDown('d');
    down = { 'a', 'd' };
    CHECK_FALSE(strip.keyStateChanged(true)); // both still held (e.g. a modifier was pressed: the poll is
                                              // modifier-agnostic, it only asks about the keys themselves)
    CHECK(state.isNoteOnForChannels(0xFFFF, 60));
    CHECK(state.isNoteOnForChannels(0xFFFF, 64));

    down = { 'd' }; // A released
    CHECK(strip.keyStateChanged(false));
    CHECK_FALSE(state.isNoteOnForChannels(0xFFFF, 60));
    CHECK(state.isNoteOnForChannels(0xFFFF, 64));

    down.clear(); // D released; nothing physically down
    CHECK(strip.keyStateChanged(false));
    CHECK_FALSE(anyNoteHeld(state));
    CHECK_FALSE(strip.keyStateChanged(false)); // nothing left to release

    // Octave / velocity keys are tracked the same way (a repeat is not a new press until released).
    strip.qwertyKeyDown('x');
    down = { 'x' };
    strip.keyStateChanged(true);
    strip.qwertyKeyDown('x');
    CHECK(strip.qwertyBaseNote() == 72);
    down.clear();
    strip.keyStateChanged(false);
    strip.qwertyKeyDown('x');
    CHECK(strip.qwertyBaseNote() == 84);
}
