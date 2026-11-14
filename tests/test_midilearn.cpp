// MIDI learn (Task 16): arm / capture / map, lock-free audio-thread path drained on the message
// thread, persistence in Settings and precedence over the built-in CC handling.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/Choices.h"
#include "dsp/Params.h"
#include "plugin/MidiLearn.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "plugin/Settings.h"
#include "ui/sections/HeaderBar.h"
#include "ui/widgets/Knob.h"

using namespace racso;

namespace
{
struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_midilearn_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File dir;
};

float norm(RacsoProcessor& proc, const juce::String& id) { return proc.apvts.getParameter(id)->getValue(); }

void setParam(RacsoProcessor& proc, const juce::String& id, float denormalised)
{
    auto* p = proc.apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(denormalised));
}

void processWith(RacsoProcessor& proc, std::initializer_list<juce::MidiMessage> messages)
{
    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    for (const auto& m : messages)
        midi.addEvent(m, 0);
    proc.processBlock(buffer, midi);
    // The engine smooths 7-bit controllers over ~5 ms: let a step settle (12 blocks of 256 samples).
    juce::MidiBuffer none;
    for (int i = 0; i < 12; ++i)
        proc.processBlock(buffer, none);
}
} // namespace

TEST_CASE("midi learn maps next cc", "[midilearn]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    auto& learn = proc.midiLearn();

    CHECK_FALSE(learn.isArmed());
    learn.arm(pid::fltCutoff);
    CHECK(learn.isArmed());
    CHECK(learn.armedParam() == pid::fltCutoff);

    learn.handleCC(1, 74, 127); // audio thread
    CHECK_FALSE(learn.isArmed()); // captured: disarmed at once
    CHECK(learn.dispatchPending()); // message thread: installs the mapping (changed)

    const auto m = learn.mappingFor(pid::fltCutoff);
    REQUIRE(m.has_value());
    CHECK(m->channel == 1);
    CHECK(m->cc == 74);
    CHECK(learn.isMapped(1, 74));
    CHECK_FALSE(learn.isMapped(2, 74)); // mappings are per channel
    CHECK(norm(proc, pid::fltCutoff) == Catch::Approx(1.0f));

    learn.handleCC(1, 74, 0);
    CHECK_FALSE(learn.dispatchPending()); // a value only, no mapping change
    CHECK(norm(proc, pid::fltCutoff) == Catch::Approx(0.0f));

    learn.handleCC(2, 74, 127); // other channel: unmapped, ignored
    learn.dispatchPending();
    CHECK(norm(proc, pid::fltCutoff) == Catch::Approx(0.0f));

    SECTION("learning another parameter on the same cc moves the mapping")
    {
        learn.arm(pid::fltRes);
        learn.handleCC(1, 74, 64);
        learn.dispatchPending();
        CHECK_FALSE(learn.mappingFor(pid::fltCutoff).has_value());
        REQUIRE(learn.mappingFor(pid::fltRes).has_value());
        CHECK(norm(proc, pid::fltRes) == Catch::Approx(64.0f / 127.0f));
    }

    SECTION("re-learning a parameter replaces its cc")
    {
        learn.arm(pid::fltCutoff);
        learn.handleCC(3, 20, 10);
        learn.dispatchPending();
        CHECK_FALSE(learn.isMapped(1, 74));
        CHECK(learn.isMapped(3, 20));
    }

    SECTION("clear and disarm")
    {
        learn.clear(pid::fltCutoff);
        CHECK_FALSE(learn.mappingFor(pid::fltCutoff).has_value());
        CHECK_FALSE(learn.isMapped(1, 74));
        learn.arm(pid::fltRes);
        learn.disarm();
        learn.handleCC(1, 30, 127);
        learn.dispatchPending();
        CHECK_FALSE(learn.mappingFor(pid::fltRes).has_value());
    }

    SECTION("unknown parameter ids are ignored")
    {
        learn.arm("no.such.param");
        CHECK_FALSE(learn.isArmed());
    }
}

TEST_CASE("midi learn survives restart", "[midilearn]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    const auto settingsFile = tmp.dir.getChildFile("settings.xml");

    SECTION("toTree / fromTree through Settings")
    {
        RacsoProcessor proc(tmp.dir, settingsFile);
        auto& learn = proc.midiLearn();
        learn.arm(pid::fltCutoff);
        learn.handleCC(1, 74, 127);
        learn.arm(pid::outVolume);
        learn.dispatchPending(); // the second arm happened before the drain; it is still armed
        learn.handleCC(16, 7, 100);
        learn.dispatchPending();

        Settings s(tmp.dir.getChildFile("other.xml"));
        s.set("midiLearn", learn.toTree().toXmlString());
        s.save();

        Settings reloaded(tmp.dir.getChildFile("other.xml"));
        const auto tree = juce::ValueTree::fromXml(reloaded.get("midiLearn", {}).toString());
        RacsoProcessor other(tmp.dir, tmp.dir.getChildFile("unused.xml"));
        other.midiLearn().fromTree(tree);
        const auto a = other.midiLearn().mappingFor(pid::fltCutoff);
        const auto b = other.midiLearn().mappingFor(pid::outVolume);
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        CHECK((a->channel == 1 && a->cc == 74));
        CHECK((b->channel == 16 && b->cc == 7));
    }

    SECTION("the processor saves on change and loads at construction")
    {
        {
            RacsoProcessor proc(tmp.dir, settingsFile);
            proc.midiLearn().arm(pid::fltRes);
            proc.midiLearn().handleCC(2, 71, 0);
            proc.dispatchPendingMidiLearn(); // what the processor's timer does
        }
        CHECK(settingsFile.existsAsFile());
        RacsoProcessor restarted(tmp.dir, settingsFile);
        const auto m = restarted.midiLearn().mappingFor(pid::fltRes);
        REQUIRE(m.has_value());
        CHECK((m->channel == 2 && m->cc == 71));

        restarted.midiLearn().clear(pid::fltRes);
        RacsoProcessor again(tmp.dir, settingsFile);
        CHECK_FALSE(again.midiLearn().mappingFor(pid::fltRes).has_value());
    }

    SECTION("malformed trees are ignored")
    {
        RacsoProcessor proc(tmp.dir, settingsFile);
        juce::ValueTree bad("MidiLearn");
        bad.appendChild(juce::ValueTree("Map").setProperty("param", "no.such", nullptr).setProperty("channel", 1, nullptr).setProperty("cc", 5, nullptr), nullptr);
        bad.appendChild(juce::ValueTree("Map").setProperty("param", pid::fltRes, nullptr).setProperty("channel", 99, nullptr).setProperty("cc", 5, nullptr), nullptr);
        bad.appendChild(juce::ValueTree("Map").setProperty("param", pid::fltSep, nullptr).setProperty("channel", 1, nullptr).setProperty("cc", 300, nullptr), nullptr);
        proc.midiLearn().fromTree(bad);
        CHECK(proc.midiLearn().toTree().getNumChildren() == 0);
    }
}

TEST_CASE("two settings objects on one file keep each other's keys", "[midilearn][settings]")
{
    TempDir tmp;
    const auto f = tmp.dir.getChildFile("settings.xml");
    Settings a(f), b(f);
    a.set("uiScale", 1.5);
    a.save();
    b.set("midiLearn", "x");
    b.save(); // must not drop a's uiScale
    a.set("uiScale", 2.0);
    a.save(); // must not drop b's midiLearn
    Settings c(f);
    CHECK(static_cast<double>(c.get("uiScale", 0.0)) == Catch::Approx(2.0));
    CHECK(c.get("midiLearn", "").toString() == "x");
}

TEST_CASE("learned ccs take precedence over built-in cc handling only when mapped", "[midilearn]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    proc.prepareToPlay(48000.0, 256);
    // Mod wheel -> chorus mix shows whether the engine received CC 1.
    setParam(proc, pid::mod(1, "src"), static_cast<float>(ModSrc::ModWheel));
    setParam(proc, pid::mod(1, "dst"), static_cast<float>(ModDst::ChorusMix));
    setParam(proc, pid::mod(1, "amt"), 1.0f);

    processWith(proc, { juce::MidiMessage::controllerEvent(1, 1, 127) });
    CHECK(proc.engine().globalMod().chorusMix > 0.5f); // unmapped: built-in handling
    CHECK(proc.lastHostModWheel() == Catch::Approx(1.0f));
    processWith(proc, { juce::MidiMessage::controllerEvent(1, 1, 0) });
    CHECK(proc.engine().globalMod().chorusMix == Catch::Approx(0.0f).margin(1e-4));

    proc.midiLearn().arm(pid::fltCutoff);
    processWith(proc, { juce::MidiMessage::controllerEvent(1, 1, 127) }); // captured by the learn
    CHECK(proc.engine().globalMod().chorusMix == Catch::Approx(0.0f).margin(1e-4));
    proc.dispatchPendingMidiLearn();
    CHECK(norm(proc, pid::fltCutoff) == Catch::Approx(1.0f));

    processWith(proc, { juce::MidiMessage::controllerEvent(1, 1, 30) });
    proc.dispatchPendingMidiLearn();
    CHECK(norm(proc, pid::fltCutoff) == Catch::Approx(30.0f / 127.0f));
    CHECK(proc.engine().globalMod().chorusMix == Catch::Approx(0.0f).margin(1e-4)); // skipped
    CHECK(proc.lastHostModWheel() == Catch::Approx(0.0f));                           // no wheel visual

    // CC 1 on another channel is not mapped: it still reaches the engine.
    processWith(proc, { juce::MidiMessage::controllerEvent(2, 1, 127) });
    CHECK(proc.engine().globalMod().chorusMix > 0.5f);

    proc.midiLearn().clear(pid::fltCutoff);
    processWith(proc, { juce::MidiMessage::controllerEvent(1, 1, 0) });
    CHECK(proc.engine().globalMod().chorusMix == Catch::Approx(0.0f).margin(1e-4));
}

TEST_CASE("midi learn fifo overflow drops values but never a learn", "[midilearn]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    auto& learn = proc.midiLearn();
    learn.arm(pid::fltCutoff);
    learn.handleCC(1, 74, 127);
    learn.dispatchPending();

    for (int i = 0; i < MidiLearn::kFifoCapacity * 3; ++i)
        learn.handleCC(1, 74, i % 128);
    learn.arm(pid::fltRes); // FIFO full: the capture must wait, not be lost
    learn.handleCC(1, 75, 5);
    CHECK(learn.isArmed());
    learn.dispatchPending();
    learn.handleCC(1, 75, 5);
    learn.dispatchPending();
    CHECK(learn.mappingFor(pid::fltRes).has_value());
}

TEST_CASE("knob context menu offers learn, clear, reset, copy and paste", "[midilearn][ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));

    const auto items = [&](const juce::String& id)
    {
        juce::StringArray texts;
        auto menu = editor.createKnobMenu(id);
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            if (it.getItem().text.isNotEmpty())
                texts.add(it.getItem().text);
        return texts;
    };

    auto texts = items(pid::fltCutoff);
    CHECK(texts.contains("Learn MIDI CC"));
    CHECK(texts.contains("Reset to default"));
    CHECK(texts.contains("Copy value"));
    CHECK(texts.contains("Paste value"));
    for (const auto& t : texts)
        CHECK_FALSE(t.startsWith("Clear MIDI CC"));

    editor.knobMenuAction(pid::fltCutoff, RacsoEditor::KnobMenu::Learn);
    CHECK(proc.midiLearn().armedParam() == pid::fltCutoff);
    editor.refreshLearnState();
    CHECK(editor.header().lcd().line(0) == juce::String::fromUTF8("LEARNING\xe2\x80\xa6"));

    proc.midiLearn().handleCC(1, 74, 127);
    proc.dispatchPendingMidiLearn();
    editor.refreshLearnState();
    CHECK(editor.header().lcd().line(0) != juce::String::fromUTF8("LEARNING\xe2\x80\xa6"));
    CHECK(items(pid::fltCutoff).contains("Clear MIDI CC (CC74)"));

    editor.knobMenuAction(pid::fltCutoff, RacsoEditor::KnobMenu::ClearCC);
    CHECK_FALSE(proc.midiLearn().mappingFor(pid::fltCutoff).has_value());

    // Copy / paste a normalised value, reset to default.
    setParam(proc, pid::fltRes, 0.3f);
    editor.knobMenuAction(pid::fltRes, RacsoEditor::KnobMenu::Copy);
    editor.knobMenuAction(pid::fltSep, RacsoEditor::KnobMenu::Paste);
    CHECK(norm(proc, pid::fltSep) == Catch::Approx(norm(proc, pid::fltRes)));
    editor.knobMenuAction(pid::fltSep, RacsoEditor::KnobMenu::Reset);
    CHECK(norm(proc, pid::fltSep) == Catch::Approx(proc.apvts.getParameter(pid::fltSep)->getDefaultValue()));

    // Every knob has the context menu installed.
    auto* knob = dynamic_cast<Knob*>(editor.controlsById().at(pid::fltCutoff));
    REQUIRE(knob != nullptr);
    CHECK(knob->onContextMenu != nullptr);
}

TEST_CASE("channel-mode ccs 120-127 are never learned and still reach the engine", "[midilearn]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    proc.prepareToPlay(48000.0, 256);
    setParam(proc, pid::aenvRelease, 0.0005f); // released voices end within a block or two
    auto& learn = proc.midiLearn();

    for (int cc = 120; cc < 128; ++cc)
        CHECK_FALSE(MidiLearn::isLearnable(cc));
    CHECK(MidiLearn::isLearnable(119));

    // Armed: a host's "all notes off" on transport stop is ignored by the learn ...
    processWith(proc, { juce::MidiMessage::noteOn(1, 60, 0.8f), juce::MidiMessage::noteOn(1, 64, 0.8f) });
    REQUIRE(proc.engine().voices().activeVoiceCount() > 0);
    learn.arm(pid::fltCutoff);
    processWith(proc, { juce::MidiMessage::controllerEvent(1, 123, 0) });
    for (int i = 0; i < 20; ++i)
        processWith(proc, {});
    // ... reaches the engine (the voices are released) ...
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
    // ... and leaves the learn armed with no mapping.
    proc.dispatchPendingMidiLearn();
    CHECK(learn.isArmed());
    CHECK_FALSE(learn.mappingFor(pid::fltCutoff).has_value());
    learn.handleCC(1, 120, 0);
    learn.handleCC(1, 127, 0);
    CHECK(learn.isArmed());
    CHECK_FALSE(learn.isMapped(1, 120));

    // The next ordinary CC is the one captured.
    learn.handleCC(1, 74, 127);
    proc.dispatchPendingMidiLearn();
    REQUIRE(learn.mappingFor(pid::fltCutoff).has_value());
    CHECK(learn.mappingFor(pid::fltCutoff)->cc == 74);
}

TEST_CASE("fromTree drops channel-mode cc mappings from old settings", "[midilearn]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    const auto settingsFile = tmp.dir.getChildFile("settings.xml");
    {
        // A settings file holding a bad mapping (CC 123) next to a good one.
        juce::ValueTree tree("MidiLearn");
        tree.appendChild(juce::ValueTree("Map").setProperty("param", pid::fltRes, nullptr).setProperty("channel", 1, nullptr).setProperty("cc", 123, nullptr), nullptr);
        tree.appendChild(juce::ValueTree("Map").setProperty("param", pid::fltCutoff, nullptr).setProperty("channel", 1, nullptr).setProperty("cc", 74, nullptr), nullptr);
        Settings s(settingsFile);
        s.set("midiLearn", tree.toXmlString());
        s.save();
    }
    RacsoProcessor proc(tmp.dir, settingsFile);
    CHECK_FALSE(proc.midiLearn().mappingFor(pid::fltRes).has_value());
    CHECK_FALSE(proc.midiLearn().isMapped(1, 123));
    CHECK(proc.midiLearn().mappingFor(pid::fltCutoff).has_value());
    CHECK(proc.midiLearn().toTree().getNumChildren() == 1);

    // CC 123 therefore still reaches the engine.
    proc.prepareToPlay(48000.0, 256);
    setParam(proc, pid::aenvRelease, 0.0005f);
    processWith(proc, { juce::MidiMessage::noteOn(1, 60, 0.8f) });
    REQUIRE(proc.engine().voices().activeVoiceCount() > 0);
    processWith(proc, { juce::MidiMessage::controllerEvent(1, 123, 0) });
    for (int i = 0; i < 20; ++i)
        processWith(proc, {});
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
}

TEST_CASE("learning cc 64 releases a held sustain pedal once", "[midilearn]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    proc.prepareToPlay(48000.0, 256);
    setParam(proc, pid::aenvRelease, 0.0005f);

    // Pedal down (built-in handling), then a note played and released: it sustains.
    processWith(proc, { juce::MidiMessage::controllerEvent(1, 64, 127), juce::MidiMessage::noteOn(1, 60, 0.8f) });
    processWith(proc, { juce::MidiMessage::noteOff(1, 60) });
    for (int i = 0; i < 20; ++i)
        processWith(proc, {});
    REQUIRE(proc.engine().voices().activeVoiceCount() > 0);

    // The pedal's CC 64 is learned while held: the engine gets one sustain-off, so the note ends.
    proc.midiLearn().arm(pid::fltCutoff);
    processWith(proc, { juce::MidiMessage::controllerEvent(1, 64, 127) });
    for (int i = 0; i < 20; ++i)
        processWith(proc, {});
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
    proc.dispatchPendingMidiLearn();
    REQUIRE(proc.midiLearn().isMapped(1, 64));

    // From now on CC 64 only drives the learned parameter: notes release normally.
    processWith(proc, { juce::MidiMessage::controllerEvent(1, 64, 127), juce::MidiMessage::noteOn(1, 62, 0.8f) });
    processWith(proc, { juce::MidiMessage::noteOff(1, 62) });
    for (int i = 0; i < 20; ++i)
        processWith(proc, {});
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
    proc.dispatchPendingMidiLearn();
    CHECK(proc.apvts.getParameter(pid::fltCutoff)->getValue() == Catch::Approx(1.0f));
}
