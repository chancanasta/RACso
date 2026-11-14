// Hidden test (not run by ctest): renders the editor headless and writes PNGs for visual review.
//   build/tests/Debug/racso_tests.exe "[.ui-snapshot]"
// Output: docs/superpowers/checks/ui-task14-100.png and ui-task14-150.png (and ui-task15-harmonic.png below)

#include <catch2/catch_test_macros.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/Choices.h"
#include "dsp/Params.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "ui/PanelLayout.h"
#include "ui/ModRings.h"
#include "ui/popovers/HarmonicEditor.h"

using namespace racso;

namespace
{
void writePng(const juce::Image& image, const juce::File& file)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream out(file);
    REQUIRE(out.openedOk());
    juce::PNGImageFormat png;
    REQUIRE(png.writeImageToStream(image, out));
}
} // namespace

TEST_CASE("editor snapshot at 100% and 150%", "[.ui-snapshot]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto tmp = juce::File::createTempFile("racso_snapshot");
    tmp.createDirectory();

    {
        RacsoProcessor proc(tmp);
        proc.presets().load(0); // show the Init patch on the LCD
        RacsoEditor editor(proc, tmp.getChildFile("settings.xml"));
        const auto outDir = juce::File(RACSO_SOURCE_DIR).getChildFile("docs/superpowers/checks");

        for (const float scale : { 1.0f, 1.5f })
        {
            editor.setUiScale(scale);
            REQUIRE(editor.getWidth() == juce::roundToInt(PanelLayout::refW * scale));
            const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
            REQUIRE(image.getWidth() == editor.getWidth());
            writePng(image, outDir.getChildFile("ui-task14-" + juce::String(juce::roundToInt(scale * 100)) + ".png"));
        }
    }
    tmp.deleteRecursively();
}

// Output: docs/superpowers/checks/ui-task15-harmonic.png (the harmonic editor overlay at 100%).
TEST_CASE("editor snapshot with the harmonic editor open", "[.ui-snapshot]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto tmp = juce::File::createTempFile("racso_snapshot");
    tmp.createDirectory();

    {
        RacsoProcessor proc(tmp);
        proc.presets().load(0);
        auto* wave = proc.apvts.getParameter(pid::osc1Wave);
        wave->setValueNotifyingHost(wave->convertTo0to1(static_cast<float>(Waveform::Custom2)));
        RacsoEditor editor(proc, tmp.getChildFile("settings.xml"));
        editor.setUiScale(1.0f);
        editor.openHarmonicEditor(1);
        REQUIRE(editor.harmonicEditor() != nullptr);
        REQUIRE(editor.harmonicEditor()->slot() == 1);

        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
        writePng(image, juce::File(RACSO_SOURCE_DIR).getChildFile("docs/superpowers/checks/ui-task15-harmonic.png"));
        editor.closeHarmonicEditor();
    }
    tmp.deleteRecursively();
}

// Output: docs/superpowers/checks/ui-task16-modmatrix.png, ui-task16-macros.png, ui-task16-browser.png
// (100%) and the same names with -200 (200%).
TEST_CASE("editor snapshots with the task 16 overlays open", "[.ui-snapshot]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto tmp = juce::File::createTempFile("racso_snapshot");
    tmp.createDirectory();

    {
        RacsoProcessor proc(tmp, tmp.getChildFile("settings.xml"));
        const auto set = [&proc](const juce::String& id, float v)
        {
            auto* p = proc.apvts.getParameter(id);
            p->setValueNotifyingHost(p->convertTo0to1(v));
        };
        for (const auto& [name, category] : { std::pair { "Sub Bass", "Bass" }, { "Glass Keys", "Keys" }, { "Slow Strings", "Pad" },
                                              { "Acid Line", "Lead" }, { "Rain Arp", "Arp" } })
            proc.presets().saveUser(name, category);
        proc.presets().load(0);
        set(pid::mod(1, "src"), static_cast<float>(ModSrc::Lfo1));
        set(pid::mod(1, "dst"), static_cast<float>(ModDst::Cutoff));
        set(pid::mod(1, "amt"), 0.4f);
        set(pid::mod(2, "src"), static_cast<float>(ModSrc::ModWheel));
        set(pid::mod(2, "dst"), static_cast<float>(ModDst::ReverbMix));
        set(pid::mod(2, "amt"), 0.6f);
        set(pid::mod(3, "src"), static_cast<float>(ModSrc::Velocity));
        set(pid::mod(3, "dst"), static_cast<float>(ModDst::Resonance));
        set(pid::mod(3, "amt"), -0.3f);
        set(pid::macro(1), 0.35f);
        set(pid::macroDst(1, 1), static_cast<float>(ModDst::Cutoff));
        set(pid::macroAmt(1, 1), 0.25f);
        set(pid::macroDst(1, 2), static_cast<float>(ModDst::Drive));
        set(pid::macroAmt(1, 2), 0.5f);
        set(pid::macroDst(3, 1), static_cast<float>(ModDst::DelayMix));
        set(pid::macroAmt(3, 1), -0.45f);

        RacsoEditor editor(proc, tmp.getChildFile("settings.xml"));
        editor.modRings().handleUpdateNowIfNeeded();
        const auto outDir = juce::File(RACSO_SOURCE_DIR).getChildFile("docs/superpowers/checks");
        const auto shoot = [&](const juce::String& name)
        {
            for (const float scale : { 1.0f, 2.0f })
            {
                editor.setUiScale(scale);
                const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
                writePng(image, outDir.getChildFile("ui-task16-" + name + (scale > 1.5f ? "-200" : "") + ".png"));
            }
        };

        editor.openModMatrix();
        REQUIRE(editor.modMatrixPanel() != nullptr);
        shoot("modmatrix");
        editor.openMacroPanel();
        REQUIRE(editor.macroPanel() != nullptr);
        shoot("macros");
        editor.openPatchBrowser();
        REQUIRE(editor.patchBrowser() != nullptr);
        shoot("browser");
        editor.closeOverlay();
        editor.setUiScale(1.0f);
    }
    tmp.deleteRecursively();
}
