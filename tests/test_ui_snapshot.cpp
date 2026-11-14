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
