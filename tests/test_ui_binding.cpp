#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/Choices.h"
#include "dsp/Params.h"
#include "dsp/VoiceManager.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "plugin/Settings.h"
#include "ui/PanelLayout.h"
#include "ui/sections/ArpSection.h"
#include "ui/sections/HeaderBar.h"
#include "ui/sections/KeyboardStrip.h"
#include "ui/sections/ModSection.h"
#include "ui/widgets/Knob.h"
#include "ui/widgets/Stepper.h"
#include "ui/widgets/WaveDisplay.h"

using namespace racso;

namespace
{
struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_ui_binding_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File dir;
};

// Parameters edited in Task 16's popovers rather than on the panel.
bool editedInPopover(const juce::String& id)
{
    for (int s = 1; s <= 8; ++s)
        if (id.startsWith("mod" + juce::String(s) + "."))
            return true;
    for (int m = 1; m <= 4; ++m)
        for (int k = 1; k <= 4; ++k)
            if (id == juce::String(pid::macroDst(m, k)) || id == juce::String(pid::macroAmt(m, k)))
                return true;
    return false;
}

template <typename T>
T* findChild(juce::Component& root)
{
    if (auto* t = dynamic_cast<T*>(&root))
        return t;
    for (auto* child : root.getChildren())
        if (auto* t = findChild<T>(*child))
            return t;
    return nullptr;
}

template <typename T>
void findAll(juce::Component& root, std::vector<T*>& out)
{
    if (auto* t = dynamic_cast<T*>(&root))
        out.push_back(t);
    for (auto* child : root.getChildren())
        findAll<T>(*child, out);
}

void setParam(RacsoProcessor& proc, const juce::String& id, float denormalised)
{
    auto* p = proc.apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(denormalised));
}
} // namespace

TEST_CASE("every non-matrix non-macro-assign parameter has exactly one control", "[ui][ui_binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));
    const auto& controls = editor.controlsById();

    juce::StringArray allIds;
    int expected = 0;
    for (auto* p : proc.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
        REQUIRE(ranged != nullptr);
        const auto id = ranged->getParameterID();
        allIds.add(id);
        if (editedInPopover(id))
        {
            INFO("popover parameter bound on the panel: " << id);
            CHECK(controls.count(id) == 0);
            continue;
        }
        ++expected;
        INFO("parameter without a control: " << id);
        CHECK(controls.count(id) == 1);
    }
    REQUIRE(allIds.size() == kParameterCount);
    CHECK(expected == 114); // 170 - 24 mod-slot - 32 macro dst/amt
    CHECK(static_cast<int>(controls.size()) == expected);
    CHECK(editor.duplicateRegistrations() == 0);

    for (const auto& [id, component] : controls)
    {
        INFO("control bound to an unknown ID: " << id);
        CHECK(allIds.contains(id));
        CHECK(component != nullptr);
        CHECK(editor.panel().isParentOf(component));
    }
}

TEST_CASE("a knob is hit at 150% through the scale transform", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));
    editor.setUiScale(1.5f);
    editor.setVisible(true); // hit-testing skips invisible components (editors start hidden off-screen)
    REQUIRE(editor.getWidth() == 1800);

    auto* cutoff = dynamic_cast<Knob*>(editor.controlsById().at(pid::fltCutoff));
    REQUIRE(cutoff != nullptr);
    // Knob centre in reference (panel) coordinates, scaled by hand to window coordinates.
    const auto ref = editor.panel().getLocalPoint(cutoff, cutoff->getLocalBounds().getCentre()).toFloat();
    const auto inWindow = (ref * 1.5f).roundToInt();
    CHECK(inWindow.x > PanelLayout::refW / 2); // really scaled: the filter sits right of centre at 1x...
    CHECK(editor.getComponentAt(inWindow) == cutoff);
    // ...and the unscaled point lands somewhere else.
    CHECK(editor.getComponentAt(ref.roundToInt()) != cutoff);
}

TEST_CASE("drag-resize is saved once, after the resizing stops", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    const auto settingsFile = tmp.dir.getChildFile("settings.xml");
    RacsoProcessor proc(tmp.dir);
    {
        RacsoEditor editor(proc, settingsFile);
        editor.setSize(1320, 770);
        editor.setSize(1500, 875);
        CHECK(editor.contentScale() == Catch::Approx(1.25f));
        // Debounced: nothing written yet.
        CHECK(!settingsFile.existsAsFile());
    }
    // A pending save is flushed when the editor closes.
    CHECK(static_cast<double>(Settings(settingsFile).get("uiScale", 1.0)) == Catch::Approx(1.25).margin(1.0e-3));
}

TEST_CASE("header steps presets and shows Pnn NAME on the lcd", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    REQUIRE(proc.presets().saveUser("Alpha", "Bass"));
    REQUIRE(proc.presets().saveUser("Beta", "Lead"));
    proc.presets().load(0);
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));
    auto& header = editor.header();
    const int n = proc.presets().size();
    REQUIRE(n >= 3);

    header.nextButton().onClick();
    CHECK(proc.presets().current() == 1);
    CHECK(header.lcd().line(0) == "P02  " + proc.presets().at(1).name.toUpperCase());
    CHECK(header.lcd().line(1) == proc.presets().at(1).category.toUpperCase());

    header.prevButton().onClick();
    header.prevButton().onClick(); // wraps
    CHECK(proc.presets().current() == n - 1);
    CHECK(header.lcd().line(0).startsWith("P" + juce::String(n).paddedLeft('0', 2)));

    // Preset changes made elsewhere (program change, state recall) reach the LCD via the poll.
    proc.presets().load(0);
    header.refreshPatch();
    CHECK(header.lcd().line(0).startsWith("P01"));

    // Touching a control shows its name and value.
    auto* res = dynamic_cast<Knob*>(editor.controlsById().at(pid::fltRes));
    REQUIRE(res != nullptr);
    REQUIRE(res->onTouch != nullptr);
    res->onTouch("Resonance", "0.50");
    CHECK(header.lcd().isShowingValue());
    CHECK(header.lcd().line(0) == "Resonance");
}

TEST_CASE("save overwrites the current user preset", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    REQUIRE(proc.presets().saveUser("Mine", "Pad"));
    const int index = proc.presets().indexOf("Mine");
    REQUIRE(index >= 0);
    REQUIRE(proc.presets().load(index));
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));

    setParam(proc, pid::fltCutoff, 432.0f);
    editor.header().saveButton().onClick();

    juce::String warning;
    const auto patch = proc.presets().read(proc.presets().indexOf("Mine"), warning);
    REQUIRE(patch.has_value());
    CHECK(patch->category == "Pad");
    proc.apvts.getParameter(pid::fltCutoff)->setValueNotifyingHost(0.0f);
    proc.applyPatch(*patch);
    CHECK(proc.apvts.getRawParameterValue(pid::fltCutoff)->load() == Catch::Approx(432.0f).margin(0.5f));
}

TEST_CASE("chord LEARN button begins and ends learning", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));
    auto* arp = findChild<ArpSection>(editor.panel());
    REQUIRE(arp != nullptr);
    auto& learn = arp->learnButton();

    CHECK(!proc.chordMemory().isLearning());
    learn.setToggleState(true, juce::dontSendNotification); // what a click does first
    learn.onClick();
    CHECK(proc.chordMemory().isLearning());
    learn.setToggleState(false, juce::dontSendNotification);
    learn.onClick();
    CHECK(!proc.chordMemory().isLearning());
}

// Final review I5: a learned chord is saved state that is not a parameter, so ending a learn must
// tell the host the state changed.
TEST_CASE("ending a chord learn notifies the host of a non-parameter state change", "[ui]")
{
    struct Counter final : juce::AudioProcessorListener
    {
        int nonParameterChanges = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override
        {
            if (d.nonParameterStateChanged)
                ++nonParameterChanges;
        }
    };

    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));
    auto* arp = findChild<ArpSection>(editor.panel());
    REQUIRE(arp != nullptr);
    auto& learn = arp->learnButton();
    Counter counter;
    proc.addListener(&counter);

    learn.setToggleState(true, juce::dontSendNotification);
    learn.onClick();
    CHECK(counter.nonParameterChanges == 0); // nothing learned yet
    learn.setToggleState(false, juce::dontSendNotification);
    learn.onClick();
    CHECK(!proc.chordMemory().isLearning());
    CHECK(counter.nonParameterChanges == 1);
    proc.removeListener(&counter);
}

TEST_CASE("on-screen keyboard and wheels reach the engine through the ui midi queue", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    proc.prepareToPlay(48000.0, 256);
    {
        RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));
        auto& keys = editor.keyboard();
        CHECK(keys.keys().getLowestVisibleKey() == KeyboardStrip::kLowestVisibleKey);
        CHECK(keys.keys().getRangeEnd() - keys.keys().getRangeStart() + 1 == 12 * KeyboardStrip::kVisibleOctaves);
        keys.shiftOctave(1);
        CHECK(keys.keys().getLowestVisibleKey() == KeyboardStrip::kLowestVisibleKey + 12);
        keys.shiftOctave(-10); // clamped
        CHECK(keys.keys().getLowestVisibleKey() == 0);

        proc.keyboardState().noteOn(1, 60, 0.8f);
        keys.pitchWheel().setValue(0.5f);
        keys.modWheel().setValue(1.0f);
        CHECK(proc.uiMidi().numReady() == 1); // wheels are latest-value atomics, not queue entries

        juce::AudioBuffer<float> buffer(2, 256);
        juce::MidiBuffer midi;
        proc.processBlock(buffer, midi);
        CHECK(proc.uiMidi().numReady() == 0);
        CHECK(proc.engine().voices().activeVoiceCount() > 0); // the note sounds
    }
    // Closing the editor releases held keys (a note-off is queued).
    CHECK(proc.uiMidi().numReady() == 1);
}

TEST_CASE("wave display rebuilds only when its inputs change", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    setParam(proc, pid::osc1Wave, static_cast<float>(Waveform::Saw));
    setParam(proc, pid::osc1Shape, 0.0f);
    WaveDisplay display(proc.waveBank(), proc.apvts, pid::osc1Wave, pid::osc1Shape, pid::osc1Pw, juce::Colours::white);
    display.setBounds(0, 0, 150, 44);
    const int base = display.rebuildCount();

    CHECK(!display.refresh()); // nothing changed
    setParam(proc, pid::osc1Pw, 0.2f);
    CHECK(!display.refresh()); // pulse width does not matter for a saw
    CHECK(display.rebuildCount() == base);

    setParam(proc, pid::osc1Wave, static_cast<float>(Waveform::Pulse));
    CHECK(display.refresh());
    // A 20 % pulse: high for about a fifth of the cycle.
    int high = 0;
    for (auto v : display.samples())
        high += v > 0.0f ? 1 : 0;
    CHECK(high == Catch::Approx(0.2 * WaveDisplay::kPoints).margin(6));

    setParam(proc, pid::osc1Pw, 0.5f);
    CHECK(display.refresh());
    CHECK(!display.refresh());
    CHECK(display.rebuildCount() == base + 2);
}

TEST_CASE("mod matrix summary shows one row per slot", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));
    auto* mod = findChild<ModSection>(editor.panel());
    REQUIRE(mod != nullptr);

    int clicks = 0;
    editor.onModMatrixClicked = [&] { ++clicks; };
    REQUIRE(mod->onClicked != nullptr);
    mod->onClicked();
    CHECK(clicks == 1);

    mod->poll();
    CHECK(mod->rowText(0) == juce::String::fromUTF8("\xe2\x80\x94"));

    setParam(proc, pid::mod(1, "src"), static_cast<float>(ModSrc::Lfo1));
    setParam(proc, pid::mod(1, "dst"), static_cast<float>(ModDst::Cutoff));
    setParam(proc, pid::mod(1, "amt"), 0.5f);
    CHECK(mod->poll());
    CHECK(mod->rowText(0) == juce::String::fromUTF8("LFO1 \xe2\x86\x92 CUTOFF  +50"));
    CHECK(!mod->poll());
}

TEST_CASE("tabbed sections keep every control reachable", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));

    // Sync swaps a rate knob for a division stepper in the same place.
    auto* rate = editor.controlsById().at(pid::lfo(1, "rate"));
    auto* div = editor.controlsById().at(pid::lfo(1, "div"));
    setParam(proc, pid::lfo(1, "sync"), 0.0f);
    CHECK(rate->isVisible());
    CHECK(!div->isVisible());
    setParam(proc, pid::lfo(1, "sync"), 1.0f);
    CHECK(!rate->isVisible());
    CHECK(div->isVisible());
    CHECK(dynamic_cast<Stepper*>(div) != nullptr);

    // LFO 2 lives on the second tab.
    auto* lfo2Rate = editor.controlsById().at(pid::lfo(2, "rate"));
    CHECK(!lfo2Rate->getParentComponent()->isVisible()); // the tab page
    auto* lfoSection = dynamic_cast<SectionBase*>(lfo2Rate->getParentComponent()->getParentComponent());
    REQUIRE(lfoSection != nullptr);
    lfoSection->setCurrentTab(1);
    CHECK(lfo2Rate->isVisible());
    CHECK(lfo2Rate->getParentComponent()->isVisible());
}

TEST_CASE("stepper steps choices with wrap and numbers with clamping", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);

    Stepper wave(juce::Colours::white, "WAVE");
    wave.setBounds(0, 0, 120, 54);
    wave.attach(proc.apvts, pid::osc1Wave);
    REQUIRE(wave.numValues() == static_cast<int>(Waveform::Count));
    juce::String touched;
    wave.onTouch = [&](const juce::String& name, const juce::String& value) { touched = name + "=" + value; };
    wave.select(0);
    wave.step(-1); // wraps to the last choice
    CHECK(wave.index() == static_cast<int>(Waveform::Custom8));
    CHECK(wave.valueText() == "Custom 8");
    CHECK(touched == "Osc 1 Wave=Custom 8");
    CHECK(juce::roundToInt(proc.apvts.getRawParameterValue(pid::osc1Wave)->load()) == static_cast<int>(Waveform::Custom8));

    Stepper semi(juce::Colours::white, "SEMI");
    semi.setBounds(0, 0, 80, 20); // inline caption: no unit in the value
    semi.attach(proc.apvts, pid::osc2Semi);
    setParam(proc, pid::osc2Semi, 12.0f);
    CHECK(semi.valueText() == "+12");
    semi.step(1); // clamps at the top
    CHECK(juce::roundToInt(proc.apvts.getRawParameterValue(pid::osc2Semi)->load()) == 12);
    semi.step(-24);
    CHECK(semi.valueText() == "-12");
}

namespace
{
// Renders `seconds` of audio in 256-sample blocks with no host MIDI.
void render(RacsoProcessor& proc, double seconds)
{
    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    for (int i = 0; i < juce::roundToInt(seconds * 48000.0 / 256.0); ++i)
    {
        midi.clear();
        proc.processBlock(buffer, midi);
    }
}
} // namespace

TEST_CASE("ui midi: wheel spam does not consume queue capacity", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    proc.prepareToPlay(48000.0, 256);
    for (int i = 0; i < 5000; ++i)
    {
        proc.sendPitchBend(std::sin(static_cast<float>(i) * 0.01f));
        proc.sendModWheel(static_cast<float>(i % 128) / 127.0f);
    }
    CHECK(proc.uiMidi().numReady() == 0);
    CHECK(proc.uiMidi().freeSpace() == UiMidiQueue::kCapacity - 1); // AbstractFifo keeps one slot empty

    // Notes still get through after the spam.
    proc.keyboardState().noteOn(1, 60, 0.8f);
    CHECK(proc.uiMidi().numReady() == 1);
    render(proc, 0.05);
    CHECK(proc.engine().voices().activeVoiceCount() > 0);
    proc.keyboardState().noteOff(1, 60, 0.0f);
    render(proc, 2.0);
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
}

TEST_CASE("ui midi: 1000 key presses while audio is stopped leave no stuck voices", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    proc.prepareToPlay(48000.0, 256);
    render(proc, 0.01);

    // processBlock is not running (device stopped, host suspended) while the keys are played.
    for (int i = 0; i < 1000; ++i)
    {
        const int note = 36 + i % 61;
        proc.keyboardState().noteOn(1, note, 0.8f);
        proc.keyboardState().noteOff(1, note, 0.0f);
    }
    CHECK(proc.uiMidi().numReady() <= UiMidiQueue::kCapacity - UiMidiQueue::kNoteOffHeadroom + 1);

    SECTION("resume without a reset")
    {
        render(proc, 3.0);
    }
    SECTION("resume after releaseResources / prepareToPlay")
    {
        proc.releaseResources();
        proc.prepareToPlay(48000.0, 256);
        render(proc, 3.0);
    }
    CHECK(proc.uiMidi().numReady() == 0);
    CHECK(proc.engine().voices().soundingNoteCount() == 0);
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
}

TEST_CASE("ui midi: bypass discards queued notes and releases held ones on resume", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    proc.prepareToPlay(48000.0, 256);

    proc.keyboardState().noteOn(1, 60, 0.8f);
    render(proc, 0.05);
    REQUIRE(proc.engine().voices().activeVoiceCount() > 0);

    // Bypassed while the key is released (its note-off is discarded with the backlog), plus a
    // stale note that must never sound.
    proc.keyboardState().noteOff(1, 60, 0.0f);
    proc.keyboardState().noteOn(1, 64, 0.8f);
    juce::AudioBuffer<float> buffer(2, 256);
    buffer.applyGain(0.0f);
    buffer.setSample(0, 0, 1.0f);
    juce::MidiBuffer midi;
    proc.processBlockBypassed(buffer, midi);
    CHECK(proc.uiMidi().numReady() == 0);
    CHECK(buffer.getMagnitude(0, buffer.getNumSamples()) == 0.0f); // a synth is silent when bypassed

    // Un-bypass: the held UI note is released, the stale one never started.
    render(proc, 3.0);
    CHECK(proc.engine().voices().soundingNoteCount() == 0);
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
    proc.keyboardState().noteOff(1, 64, 0.0f); // late release of the discarded note is harmless
    render(proc, 0.1);
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
}

TEST_CASE("ui midi: note-ons are refused near capacity but note-offs still fit", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);

    // 400 held keys across four channels, no audio running.
    for (int i = 0; i < 400; ++i)
        proc.keyboardState().noteOn(1 + i / 100, i % 100, 0.8f);
    const int accepted = proc.uiMidi().numReady();
    CHECK(accepted > 0);
    CHECK(accepted < 400);                                                    // later note-ons were refused
    CHECK(proc.uiMidi().freeSpace() >= accepted);                             // room for every note-off
    CHECK(proc.uiMidi().freeSpace() >= UiMidiQueue::kNoteOffHeadroom - 1);

    // A refused note's note-off is dropped; every accepted note's note-off is queued.
    proc.keyboardState().noteOff(4, 99, 0.0f);
    CHECK(proc.uiMidi().numReady() == accepted);
    for (int i = 0; i < 400; ++i)
        proc.keyboardState().noteOff(1 + i / 100, i % 100, 0.0f);
    CHECK(proc.uiMidi().numReady() == 2 * accepted);

    // Single-channel playing (the on-screen keyboard): all 128 keys held at once are accepted.
    proc.prepareToPlay(48000.0, 256);
    render(proc, 0.01);
    for (int n = 0; n < 128; ++n)
        proc.keyboardState().noteOn(1, n, 0.8f);
    CHECK(proc.uiMidi().numReady() == 128);
    for (int n = 0; n < 128; ++n)
        proc.keyboardState().noteOff(1, n, 0.0f);
    CHECK(proc.uiMidi().numReady() == 256);
    render(proc, 3.0);
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
}
