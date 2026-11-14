#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/Params.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "plugin/Settings.h"
#include "ui/PanelLayout.h"
#include "ui/widgets/Knob.h"
#include "ui/widgets/Lcd.h"
#include "ui/widgets/Switch.h"
#include "ui/widgets/Wheel.h"

using namespace racso;

namespace
{
struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_ui_test_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File dir;
};

constexpr SectionId kAllSections[] = { SectionId::Header,    SectionId::Osc1,       SectionId::Osc2,      SectionId::Mix,
                                       SectionId::Filter,    SectionId::Envelopes,  SectionId::Lfo,       SectionId::ArpChord,
                                       SectionId::VoiceGlide, SectionId::ModMatrix, SectionId::Fx,        SectionId::Macros,
                                       SectionId::Master,    SectionId::Keyboard };

juce::MouseEvent mouseEventFor(juce::Component& c, juce::ModifierKeys mods, int clicks)
{
    const auto pos = c.getLocalBounds().getCentre().toFloat();
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             pos,
             mods,
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &c,
             &c,
             now,
             pos,
             now,
             clicks,
             false };
}

juce::MouseEvent dragTo(juce::Component& c, juce::Point<float> start, juce::Point<float> pos, juce::ModifierKeys mods)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             pos,
             mods,
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &c,
             &c,
             now,
             start,
             now,
             1,
             true };
}
} // namespace

TEST_CASE("sections tile without overlap", "[ui]")
{
    const juce::Rectangle<int> panel(0, 0, PanelLayout::refW, PanelLayout::refH);
    for (auto id : kAllSections)
    {
        const auto r = PanelLayout::section(id);
        INFO("section " << static_cast<int>(id));
        CHECK(!r.isEmpty());
        CHECK(panel.contains(r));
    }
    for (size_t i = 0; i < std::size(kAllSections); ++i)
        for (size_t j = i + 1; j < std::size(kAllSections); ++j)
        {
            INFO("sections " << i << " and " << j);
            CHECK(!PanelLayout::section(kAllSections[i]).intersects(PanelLayout::section(kAllSections[j])));
        }
}

TEST_CASE("scale preserves aspect", "[ui]")
{
    CHECK(PanelLayout::scaleFor(1800, 1050) == Catch::Approx(1.5f));
    CHECK(PanelLayout::scaleFor(1200, 1000) == Catch::Approx(1.0f)); // limited by width
    CHECK(PanelLayout::scaleFor(2400, 700) == Catch::Approx(1.0f));  // limited by height
    CHECK(PanelLayout::scaleFor(900, 525) == Catch::Approx(0.75f));
}

TEST_CASE("knob double click resets to default", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    auto* param = proc.apvts.getParameter(pid::fltCutoff);
    REQUIRE(param != nullptr);

    Knob knob(juce::Colour(0xffffcc33), "CUTOFF");
    knob.setBounds(0, 0, 60, 76);
    knob.attach(proc.apvts, pid::fltCutoff);

    param->setValueNotifyingHost(0.93f);
    REQUIRE(param->getValue() != Catch::Approx(param->getDefaultValue()).margin(1.0e-3));
    REQUIRE(knob.valueToProportionOfLength(knob.getValue()) == Catch::Approx(0.93).margin(1.0e-3));

    knob.mouseDoubleClick(mouseEventFor(knob, {}, 2));
    CHECK(param->getValue() == Catch::Approx(param->getDefaultValue()).margin(1.0e-4));
}

TEST_CASE("knob drag is vertical and shift drags finely", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    auto* param = proc.apvts.getParameter(pid::reverbMix);
    REQUIRE(param != nullptr);

    Knob knob(juce::Colour(0xffc48bff), "MIX");
    knob.setBounds(0, 0, 60, 76);
    knob.attach(proc.apvts, pid::reverbMix);
    param->setValueNotifyingHost(0.5f);

    juce::String touchedName, touchedValue;
    knob.onTouch = [&](const juce::String& n, const juce::String& v) { touchedName = n; touchedValue = v; };

    const juce::Point<float> start(30.0f, 30.0f);
    const auto drag = [&](float dy, juce::ModifierKeys mods)
    {
        knob.mouseDown(dragTo(knob, start, start, mods));
        knob.mouseDrag(dragTo(knob, start, start.translated(0.0f, dy), mods));
        knob.mouseUp(dragTo(knob, start, start.translated(0.0f, dy), mods));
    };

    // Coarse: 20 px up moves the normalised value by 20 / Knob::kDragPixels.
    drag(-20.0f, {});
    const float coarse = param->getValue() - 0.5f;
    CHECK(coarse == Catch::Approx(20.0f / Knob::kDragPixels).margin(1.0e-3));
    CHECK(touchedName == param->getName(64));
    CHECK(touchedValue.isNotEmpty());

    // Horizontal motion does nothing.
    param->setValueNotifyingHost(0.5f);
    knob.mouseDown(dragTo(knob, start, start, {}));
    knob.mouseDrag(dragTo(knob, start, start.translated(40.0f, 0.0f), {}));
    knob.mouseUp(dragTo(knob, start, start.translated(40.0f, 0.0f), {}));
    CHECK(param->getValue() == Catch::Approx(0.5f).margin(1.0e-4));

    // Fine: the same motion with Shift moves a tenth as far.
    param->setValueNotifyingHost(0.5f);
    drag(-20.0f, juce::ModifierKeys::shiftModifier);
    CHECK(param->getValue() - 0.5f == Catch::Approx(coarse * 0.1f).margin(1.0e-4));
}

TEST_CASE("knob right click calls the context menu hook without changing the value", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    auto* param = proc.apvts.getParameter(pid::reverbMix);
    Knob knob(juce::Colour(0xffc48bff), "MIX");
    knob.setBounds(0, 0, 60, 76);
    knob.attach(proc.apvts, pid::reverbMix);
    param->setValueNotifyingHost(0.25f);

    int menus = 0;
    knob.onContextMenu = [&] { ++menus; };
    const auto mods = juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier);
    knob.mouseDown(mouseEventFor(knob, mods, 1));
    knob.mouseUp(mouseEventFor(knob, mods, 1));
    CHECK(menus == 1);
    CHECK(param->getValue() == Catch::Approx(0.25f).margin(1.0e-4));
}

TEST_CASE("lcd shows a value and reverts to the patch", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    Lcd lcd;
    lcd.showPatch("Init Patch", 0);
    CHECK(lcd.line(0).contains("P01"));
    CHECK(lcd.line(0).containsIgnoreCase("Init Patch"));
    CHECK(!lcd.isShowingValue());

    lcd.showValue("Cutoff", "1.20 kHz");
    CHECK(lcd.isShowingValue());
    CHECK(lcd.line(0) == "Cutoff");
    CHECK(lcd.line(1) == "1.20 kHz");
    CHECK(lcd.revertDelayMs() == 1500);

    lcd.revertNow(); // what the 1.5 s timer calls
    CHECK(!lcd.isShowingValue());
    CHECK(lcd.line(0).containsIgnoreCase("Init Patch"));
}

TEST_CASE("switch follows and sets a choice parameter", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    auto* param = proc.apvts.getParameter(pid::fltMode);
    Switch sw(juce::Colour(0xffffcc33), "MODE");
    sw.setBounds(0, 0, 60, 100);
    sw.attach(proc.apvts, pid::fltMode);
    REQUIRE(sw.numPositions() == 5);

    param->setValueNotifyingHost(param->convertTo0to1(3.0f));
    CHECK(sw.index() == 3);

    sw.select(1);
    CHECK(param->convertFrom0to1(param->getValue()) == Catch::Approx(1.0f));
}

TEST_CASE("pitch wheel springs back, mod wheel stays", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    Wheel pitch(Wheel::Kind::Pitch);
    Wheel mod(Wheel::Kind::Mod);
    for (auto* w : { &pitch, &mod })
    {
        w->setBounds(0, 0, 24, 120);
        const juce::Point<float> start(12.0f, 60.0f);
        w->mouseDown(dragTo(*w, start, start, {}));
        w->mouseDrag(dragTo(*w, start, start.translated(0.0f, -40.0f), {}));
        CHECK(w->value() > 0.1f);
        w->mouseUp(dragTo(*w, start, start.translated(0.0f, -40.0f), {}));
    }
    CHECK(pitch.value() == 0.0f);
    CHECK(mod.value() > 0.1f);
}

TEST_CASE("editor restores the saved ui scale and keeps 12:7", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    const auto settingsFile = tmp.dir.getChildFile("settings.xml");
    {
        Settings s(settingsFile);
        s.set("uiScale", 1.5);
        s.save();
    }
    RacsoProcessor proc(tmp.dir);
    {
        RacsoEditor editor(proc, settingsFile);
        CHECK(editor.getWidth() == 1800);
        CHECK(editor.getHeight() == 1050);
        CHECK(editor.contentScale() == Catch::Approx(1.5f));

        editor.setUiScale(0.75f);
        CHECK(editor.getWidth() == 900);
        CHECK(editor.getHeight() == 525);
        CHECK(editor.contentScale() == Catch::Approx(0.75f));

        auto* c = editor.getConstrainer();
        REQUIRE(c != nullptr);
        CHECK(c->getFixedAspectRatio() == Catch::Approx(12.0 / 7.0));
        CHECK(c->getMinimumWidth() == 900);
        CHECK(c->getMinimumHeight() == 525);
        CHECK(c->getMaximumWidth() == 3840);
        CHECK(c->getMaximumHeight() == 2240);
    }
    CHECK(static_cast<double>(Settings(settingsFile).get("uiScale", 1.0)) == Catch::Approx(0.75));
}

TEST_CASE("processor creates the RACso editor", "[ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    const auto settingsFile = tmp.dir.getChildFile("settings.xml");
    {
        Settings s(settingsFile);
        s.set("uiScale", 1.25);
        s.save();
    }
    RacsoProcessor proc(tmp.dir);

    // Without an installed factory the core library falls back to JUCE's generic editor.
    RacsoProcessor::editorFactory = nullptr;
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
        CHECK(dynamic_cast<juce::GenericAudioProcessorEditor*>(ed.get()) != nullptr);
    }

    // The plugin entry point installs the RACso editor factory; here it reads a temp settings file
    // (never the user's %APPDATA% settings).
    RacsoProcessor::editorFactory = [settingsFile](RacsoProcessor& p) -> juce::AudioProcessorEditor*
    { return new RacsoEditor(p, settingsFile); };
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
        auto* racso = dynamic_cast<RacsoEditor*>(ed.get());
        REQUIRE(racso != nullptr);
        CHECK(racso->getWidth() == 1500); // the injected settings' uiScale
    }
    RacsoProcessor::editorFactory = nullptr;
}
