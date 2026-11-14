// Task 17: standalone support in the plugin core: "lastPatch" persistence and the MENU gating.

#include <catch2/catch_test_macros.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "plugin/Settings.h"

using namespace racso;

namespace
{
struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_standalone_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File dir;
};

juce::String lastPatchOnDisk(const juce::File& settingsFile)
{
    return Settings(settingsFile).get("lastPatch", juce::String()).toString();
}
} // namespace

TEST_CASE("loading a patch writes Settings lastPatch", "[standalone]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    const auto settingsFile = tmp.dir.getChildFile("settings.xml");
    RacsoProcessor proc(tmp.dir, settingsFile);

    CHECK(lastPatchOnDisk(settingsFile).isEmpty()); // nothing loaded yet

    REQUIRE(proc.presets().load(proc.presets().indexOf("Init")));
    CHECK(lastPatchOnDisk(settingsFile) == "Init");

    REQUIRE(proc.presets().saveUser("Mine", "User"));
    const int mine = proc.presets().indexOf("Mine");
    REQUIRE(mine >= 0);
    REQUIRE(proc.presets().load(mine));
    CHECK(lastPatchOnDisk(settingsFile) == "Mine");
    CHECK(proc.settings().get("lastPatch", juce::String()).toString() == "Mine");

    REQUIRE(proc.presets().load(proc.presets().indexOf("Init")));
    CHECK(lastPatchOnDisk(settingsFile) == "Init"); // every load, not just the first
}

TEST_CASE("restoreLastPatch loads the stored patch by name and falls back to Init", "[standalone]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    const auto settingsFile = tmp.dir.getChildFile("settings.xml");
    {
        RacsoProcessor first(tmp.dir, settingsFile);
        REQUIRE(first.presets().saveUser("Mine", "User"));
        REQUIRE(first.presets().load(first.presets().indexOf("Mine")));
    }
    {
        RacsoProcessor next(tmp.dir, settingsFile);
        CHECK(next.presets().current() < 0);
        next.restoreLastPatch();
        CHECK(next.presets().currentName() == "Mine");
    }
    {
        Settings s(settingsFile);
        s.set("lastPatch", "No Such Patch");
        s.save();
        RacsoProcessor next(tmp.dir, settingsFile);
        next.restoreLastPatch();
        CHECK(next.presets().currentName() == "Init");
    }
    {
        const auto emptySettings = tmp.dir.getChildFile("empty.xml");
        RacsoProcessor next(tmp.dir, emptySettings);
        next.restoreLastPatch();
        CHECK(next.presets().currentName() == "Init");
    }
}

TEST_CASE("MENU offers Audio/MIDI Settings only in the standalone app", "[standalone]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    RacsoEditor editor(proc, tmp.dir.getChildFile("ui.xml"));

    auto hasAudioItem = [&]
    {
        auto menu = editor.createMainMenu();
        juce::PopupMenu::MenuItemIterator it(menu);
        while (it.next())
            if (it.getItem().text.startsWith("Audio/MIDI Settings"))
                return true;
        return false;
    };

    // The test binary is not the standalone app (JUCEApplicationBase::isStandaloneApp() is false).
    CHECK_FALSE(hasAudioItem());

    // Even with a handler installed (the standalone app does this), a plug-in instance never shows it.
    bool opened = false;
    RacsoEditor::audioSettingsHandler = [&] { opened = true; };
    CHECK_FALSE(hasAudioItem());
    CHECK_FALSE(opened);
    RacsoEditor::audioSettingsHandler = nullptr;
}
