// Hidden test (not run by ctest): renders the editor headless and writes PNGs for visual review.
//   build/tests/Debug/racso_tests.exe "[.ui-snapshot]"
// Output: docs/superpowers/checks/ui-task13-100.png and ui-task13-200.png

#include <catch2/catch_test_macros.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "ui/PanelLayout.h"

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

TEST_CASE("editor snapshot at 100% and 200%", "[.ui-snapshot]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto tmp = juce::File::createTempFile("racso_snapshot");
    tmp.createDirectory();

    {
        RacsoProcessor proc(tmp);
        proc.presets().load(0); // show the Init patch on the LCD
        RacsoEditor editor(proc, tmp.getChildFile("settings.xml"));
        const auto outDir = juce::File(RACSO_SOURCE_DIR).getChildFile("docs/superpowers/checks");

        for (const float scale : { 1.0f, 2.0f })
        {
            editor.setUiScale(scale);
            REQUIRE(editor.getWidth() == juce::roundToInt(PanelLayout::refW * scale));
            const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
            REQUIRE(image.getWidth() == editor.getWidth());
            writePng(image, outDir.getChildFile("ui-task13-" + juce::String(juce::roundToInt(scale * 100)) + ".png"));
        }
    }
    tmp.deleteRecursively();
}
