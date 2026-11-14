// Mod matrix / macro panels and knob modulation rings (Task 16).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/Choices.h"
#include "dsp/Params.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "ui/ModRings.h"
#include "ui/popovers/MacroPanel.h"
#include "ui/popovers/ModMatrixPanel.h"
#include "ui/widgets/Knob.h"

using namespace racso;

namespace
{
struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_popovers_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File dir;
};

void setParam(RacsoProcessor& proc, const juce::String& id, float denormalised)
{
    auto* p = proc.apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(denormalised));
}

float value(RacsoProcessor& proc, const juce::String& id) { return proc.apvts.getRawParameterValue(id)->load(); }
} // namespace

TEST_CASE("mod matrix panel binds 8 rows to the slot parameters", "[ui][modpanel]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));

    editor.openModMatrix();
    auto* panel = editor.modMatrixPanel();
    REQUIRE(panel != nullptr);
    CHECK(panel->sourceBox(0).getNumItems() == static_cast<int>(ModSrc::Count));
    CHECK(panel->destBox(7).getNumItems() == static_cast<int>(ModDst::Count));

    // UI -> parameter.
    panel->sourceBox(2).setSelectedItemIndex(static_cast<int>(ModSrc::Lfo2), juce::sendNotificationSync);
    panel->destBox(2).setSelectedItemIndex(static_cast<int>(ModDst::Resonance), juce::sendNotificationSync);
    panel->amountSlider(2).setValue(-0.25, juce::sendNotificationSync);
    CHECK(juce::roundToInt(value(proc, pid::mod(3, "src"))) == static_cast<int>(ModSrc::Lfo2));
    CHECK(juce::roundToInt(value(proc, pid::mod(3, "dst"))) == static_cast<int>(ModDst::Resonance));
    CHECK(value(proc, pid::mod(3, "amt")) == Catch::Approx(-0.25f));

    // Parameter (host automation) -> UI.
    setParam(proc, pid::mod(8, "src"), static_cast<float>(ModSrc::Velocity));
    setParam(proc, pid::mod(8, "dst"), static_cast<float>(ModDst::DelayMix));
    setParam(proc, pid::mod(8, "amt"), 0.5f);
    CHECK(panel->sourceBox(7).getSelectedItemIndex() == static_cast<int>(ModSrc::Velocity));
    CHECK(panel->destBox(7).getSelectedItemIndex() == static_cast<int>(ModDst::DelayMix));
    CHECK(panel->amountSlider(7).getValue() == Catch::Approx(0.5));

    // FX destinations carry the global-sources tooltip; others do not.
    const juce::String fxTip = "Responds to global sources only (mono LFOs, wheel, aftertouch, expression, bend, macros)";
    CHECK(juce::String(ModMatrixPanel::kFxTooltip) == fxTip);
    CHECK(panel->destBox(7).getTooltip() == fxTip);
    CHECK(panel->destBox(2).getTooltip() != fxTip);
    for (auto d : { ModDst::ChorusMix, ModDst::ReverbMix })
    {
        panel->destBox(2).setSelectedItemIndex(static_cast<int>(d), juce::sendNotificationSync);
        CHECK(panel->destBox(2).getTooltip() == fxTip);
    }

    // The matrix summary opens the panel; Close closes it.
    editor.closeOverlay();
    CHECK(editor.modMatrixPanel() == nullptr);
    editor.onModMatrixClicked();
    REQUIRE(editor.modMatrixPanel() != nullptr);
    editor.modMatrixPanel()->closeButton().onClick();
    CHECK(editor.modMatrixPanel() == nullptr);
}

TEST_CASE("macro panel binds 4 x 4 assignments", "[ui][modpanel]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));

    editor.onMacroPanelClicked();
    auto* panel = editor.macroPanel();
    REQUIRE(panel != nullptr);
    panel->destBox(3, 1).setSelectedItemIndex(static_cast<int>(ModDst::Drive), juce::sendNotificationSync);
    panel->amountSlider(3, 1).setValue(0.75, juce::sendNotificationSync);
    CHECK(juce::roundToInt(value(proc, pid::macroDst(4, 2))) == static_cast<int>(ModDst::Drive));
    CHECK(value(proc, pid::macroAmt(4, 2)) == Catch::Approx(0.75f));

    setParam(proc, pid::macroDst(1, 4), static_cast<float>(ModDst::Cutoff));
    CHECK(panel->destBox(0, 3).getSelectedItemIndex() == static_cast<int>(ModDst::Cutoff));

    // Opening another overlay replaces this one.
    editor.openModMatrix();
    CHECK(editor.macroPanel() == nullptr);
    CHECK(editor.modMatrixPanel() != nullptr);
}

TEST_CASE("destination knobs show the summed static modulation amount", "[ui][modpanel]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));
    auto knob = [&](const char* id) { return dynamic_cast<Knob*>(editor.controlsById().at(id)); };
    REQUIRE(knob(pid::fltCutoff) != nullptr);

    CHECK(ModRings::paramFor(ModDst::Cutoff) == juce::String(pid::fltCutoff));
    CHECK(ModRings::paramFor(ModDst::Osc1Shape) == juce::String(pid::osc1Shape));
    CHECK(ModRings::paramFor(ModDst::ReverbMix) == juce::String(pid::reverbMix));
    CHECK(ModRings::paramFor(ModDst::Osc1Pitch).isEmpty());
    CHECK(ModRings::paramFor(ModDst::None).isEmpty());

    setParam(proc, pid::mod(1, "src"), static_cast<float>(ModSrc::Lfo1));
    setParam(proc, pid::mod(1, "dst"), static_cast<float>(ModDst::Cutoff));
    setParam(proc, pid::mod(1, "amt"), 0.5f);
    setParam(proc, pid::macroDst(2, 3), static_cast<float>(ModDst::Cutoff));
    setParam(proc, pid::macroAmt(2, 3), 0.25f);
    setParam(proc, pid::mod(2, "src"), static_cast<float>(ModSrc::None)); // unused slot: ignored
    setParam(proc, pid::mod(2, "dst"), static_cast<float>(ModDst::Cutoff));
    setParam(proc, pid::mod(2, "amt"), 1.0f);
    setParam(proc, pid::mod(3, "src"), static_cast<float>(ModSrc::Velocity));
    setParam(proc, pid::mod(3, "dst"), static_cast<float>(ModDst::Resonance));
    setParam(proc, pid::mod(3, "amt"), -0.4f);

    CHECK(knob(pid::fltCutoff)->modulationAmount() == Catch::Approx(0.0f)); // async: not yet
    editor.modRings().handleUpdateNowIfNeeded();
    CHECK(knob(pid::fltCutoff)->modulationAmount() == Catch::Approx(0.75f));
    CHECK(knob(pid::fltRes)->modulationAmount() == Catch::Approx(-0.4f));
    CHECK(knob(pid::fltSep)->modulationAmount() == Catch::Approx(0.0f));

    setParam(proc, pid::mod(1, "dst"), static_cast<float>(ModDst::Drive));
    editor.modRings().handleUpdateNowIfNeeded();
    CHECK(knob(pid::fltCutoff)->modulationAmount() == Catch::Approx(0.25f));
    CHECK(knob(pid::fltDrive)->modulationAmount() == Catch::Approx(0.5f));

    // Sums are clamped to the ring's range.
    setParam(proc, pid::macroDst(1, 1), static_cast<float>(ModDst::Drive));
    setParam(proc, pid::macroAmt(1, 1), 1.0f);
    editor.modRings().handleUpdateNowIfNeeded();
    CHECK(knob(pid::fltDrive)->modulationAmount() == Catch::Approx(1.0f));
}
