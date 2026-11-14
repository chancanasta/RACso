// Patch browser (Task 16): filtering, preset name rules, and the browser / dialog UI.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/Params.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "plugin/PresetManager.h"
#include "ui/popovers/PatchBrowser.h"
#include "ui/popovers/PresetDialogs.h"
#include "ui/sections/HeaderBar.h"

using namespace racso;

namespace
{
struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_browser_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File dir;
};

PresetManager makeManager(const juce::File& folder)
{
    return PresetManager([](const Patch&) {},
                         [](const juce::String& n, const juce::String& c)
                         {
                             Patch p;
                             p.name = n;
                             p.category = c;
                             return p;
                         },
                         folder);
}

// The five-patch fixture.
void writeFixture(PresetManager& pm)
{
    REQUIRE(pm.saveUser("Sub Bass", "Bass"));
    REQUIRE(pm.saveUser("Fat Bass", "Bass"));
    REQUIRE(pm.saveUser("Sub Pad", "Pad"));
    REQUIRE(pm.saveUser("Subtle Lead", "Lead"));
    REQUIRE(pm.saveUser("Wobble", "Bass"));
}

// Names of the user presets among `indices` (the factory bank's contents do not matter here).
juce::StringArray names(const PresetManager& pm, const std::vector<int>& indices)
{
    juce::StringArray out;
    for (int i : indices)
        if (!pm.at(i).factory)
            out.add(pm.at(i).name);
    return out;
}
} // namespace

TEST_CASE("browser filters by category and search", "[browser]")
{
    TempDir tmp;
    auto pm = makeManager(tmp.dir);
    pm.scan();
    writeFixture(pm);
    const int nFactory = pm.size() - 5;

    const auto bassSub = pm.filter("Bass", "sub");
    REQUIRE(names(pm, bassSub) == juce::StringArray { "Sub Bass" });

    CHECK(names(pm, pm.filter("Bass", "SUB")) == juce::StringArray { "Sub Bass" }); // case-insensitive
    CHECK(names(pm, pm.filter("Bass", "")) == juce::StringArray { "Fat Bass", "Sub Bass", "Wobble" });
    CHECK(names(pm, pm.filter("All", "sub")) == juce::StringArray { "Sub Bass", "Sub Pad", "Subtle Lead" });
    CHECK(names(pm, pm.filter("All", "  tle ")).size() == 1); // search is trimmed
    CHECK(pm.filter("All", "").size() == static_cast<size_t>(pm.size()));
    CHECK(pm.filter("", "").size() == static_cast<size_t>(pm.size()));
    CHECK(names(pm, pm.filter("FX", "")).isEmpty());
    CHECK(names(pm, pm.filter("Pad", "bass")).isEmpty());
    for (const int i : pm.filter("Bass", "")) // factory entries included: all of the category
        CHECK(pm.at(i).category == "Bass");
    CHECK(static_cast<int>(pm.filter("All", "").size()) == nFactory + 5);
}

TEST_CASE("user preset names never shadow factory presets", "[browser]")
{
    TempDir tmp;
    auto pm = makeManager(tmp.dir);
    pm.scan();
    REQUIRE(pm.size() >= 1);
    const auto factoryName = pm.at(0).name; // "Init"
    REQUIRE(pm.at(0).factory);
    const int before = pm.size();

    CHECK_FALSE(pm.saveUser(factoryName, "User"));
    CHECK(pm.lastError().isNotEmpty());
    CHECK_FALSE(pm.saveUser(factoryName.toUpperCase(), "User")); // case-insensitive
    CHECK(pm.size() == before);
    CHECK_FALSE(tmp.dir.getChildFile(factoryName + ".racso").exists());
    CHECK(pm.nameError(factoryName).isNotEmpty());

    REQUIRE(pm.saveUser("Mine", "Pad"));
    const int mine = pm.indexOf("Mine");
    CHECK_FALSE(pm.renameUser(mine, factoryName));
    CHECK_FALSE(pm.renameUser(mine, factoryName.toLowerCase()));
    CHECK(pm.at(mine).name == "Mine");
}

TEST_CASE("case-only clashes with a user preset are the same preset", "[browser]")
{
    TempDir tmp;
    auto pm = makeManager(tmp.dir);
    pm.scan();
    REQUIRE(pm.saveUser("Alpha", "Pad"));
    const int before = pm.size();
    const int alpha = pm.indexOf("Alpha");

    CHECK(pm.findUser("ALPHA") == alpha);
    CHECK(pm.findUser("alpha") == alpha);
    CHECK(pm.findUser("Beta") == -1);
    CHECK(pm.nameError("aLpHa").isEmpty()); // usable: it means overwrite (the UI asks first)

    REQUIRE(pm.saveUser("ALPHA", "Lead")); // overwrites Alpha, keeps its name
    CHECK(pm.size() == before);
    CHECK(pm.indexOf("Alpha") == alpha);
    CHECK(pm.at(alpha).category == "Lead");
    CHECK(pm.indexOf("ALPHA") == -1);
    CHECK(tmp.dir.findChildFiles(juce::File::findFiles, false, "*.racso").size() == 1);

    REQUIRE(pm.saveUser("Beta", "Pad"));
    CHECK_FALSE(pm.renameUser(pm.indexOf("Beta"), "alpha")); // taken (case-insensitively)
    REQUIRE(pm.renameUser(pm.indexOf("Beta"), "BETA"));      // case-only rename of itself is fine
    CHECK(pm.indexOf("BETA") >= 0);
}

TEST_CASE("windows reserved names are rejected", "[browser]")
{
    TempDir tmp;
    auto pm = makeManager(tmp.dir);
    pm.scan();
    const int before = pm.size();
    for (const auto* bad : { "CON", "prn", "Aux", "NUL", "COM1", "com9", "LPT1", "lpt9", "CON.backup", " nul " })
    {
        INFO(bad);
        CHECK(PresetManager::isReservedName(bad));
        CHECK_FALSE(pm.saveUser(bad, "User"));
        CHECK(pm.nameError(bad).isNotEmpty());
    }
    for (const auto* ok : { "Console", "COM10", "LPT", "Nullify", "AUX Bass", "COM0x" })
    {
        INFO(ok);
        CHECK_FALSE(PresetManager::isReservedName(ok));
    }
    CHECK(pm.size() == before);
    REQUIRE(pm.saveUser("Fine", "User"));
    CHECK_FALSE(pm.renameUser(pm.indexOf("Fine"), "LPT3"));
}

TEST_CASE("patch browser lists, filters and loads on double-click", "[browser][ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    auto& pm = proc.presets();
    writeFixture(pm);
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));

    editor.openPatchBrowser();
    auto* browser = editor.patchBrowser();
    REQUIRE(browser != nullptr);
    CHECK(browser->visibleRows().size() == static_cast<size_t>(pm.size()));
    CHECK(browser->categories() == juce::StringArray { "All", "Bass", "Lead", "Pad", "Keys", "Arp", "FX", "User" });

    browser->setCategory("Bass");
    browser->setSearch("sub");
    REQUIRE(browser->visibleRows().size() == 1);
    CHECK(browser->rowText(0) == "Sub Bass");
    CHECK(browser->rowBadge(0) == "USER");

    browser->setCategory("All");
    browser->setSearch("");
    CHECK(browser->rowBadge(0) == "FACTORY");

    // Delete / Rename only for user presets.
    browser->selectRow(0);
    CHECK_FALSE(browser->deleteButton().isEnabled());
    CHECK_FALSE(browser->renameButton().isEnabled());
    browser->setSearch("wobble");
    browser->selectRow(0);
    CHECK(browser->deleteButton().isEnabled());

    // Double-click loads.
    auto* cutoff = proc.apvts.getParameter(pid::fltCutoff);
    cutoff->setValueNotifyingHost(0.123f);
    browser->rowDoubleClicked(0);
    CHECK(pm.currentName() == "Wobble");

    // The LCD opens it, Escape / Close closes it.
    editor.closeOverlay();
    CHECK(editor.patchBrowser() == nullptr);
    editor.header().lcd().onClick();
    CHECK(editor.patchBrowser() != nullptr);
    editor.patchBrowser()->closeButton().onClick();
    CHECK(editor.patchBrowser() == nullptr);
}

TEST_CASE("save as warns before overwriting and refuses factory names", "[browser][ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir, tmp.dir.getChildFile("settings.xml"));
    auto& pm = proc.presets();
    REQUIRE(pm.saveUser("Alpha", "Pad"));
    juce::Component parent;
    juce::LookAndFeel_V4 lnf;
    PresetDialogs dialogs(pm, parent, lnf);
    int changes = 0;
    dialogs.onPresetsChanged = [&] { ++changes; };

    auto* cutoff = proc.apvts.getParameter(pid::fltCutoff);
    cutoff->setValueNotifyingHost(0.2f);
    dialogs.requestSave("alpha", "Lead"); // case-only clash: asks first
    REQUIRE(dialogs.isShowing());
    CHECK(dialogs.dialogTitle() == "Overwrite Preset?");
    CHECK(pm.at(pm.indexOf("Alpha")).category == "Pad"); // not yet written
    dialogs.respond(0);                                    // Cancel
    CHECK_FALSE(dialogs.isShowing());
    CHECK(pm.at(pm.indexOf("Alpha")).category == "Pad");
    CHECK(changes == 0);

    dialogs.requestSave("Alpha", "Lead");
    REQUIRE(dialogs.isShowing());
    dialogs.respond(1); // Overwrite
    CHECK(pm.at(pm.indexOf("Alpha")).category == "Lead");
    CHECK(changes == 1);

    dialogs.requestSave(pm.at(0).name, "User"); // factory name: refused with a message
    REQUIRE(dialogs.isShowing());
    CHECK(dialogs.dialogTitle() == "Can't Save Preset");
    dialogs.respond(1);
    CHECK_FALSE(dialogs.isShowing());

    dialogs.requestSave("Brand New", "Bass"); // no clash: saved at once
    CHECK_FALSE(dialogs.isShowing());
    CHECK(pm.indexOf("Brand New") >= 0);
    CHECK(changes == 2);

    dialogs.confirmDelete(pm.indexOf("Brand New"));
    REQUIRE(dialogs.isShowing());
    CHECK(dialogs.dialogTitle() == "Delete Preset?");
    dialogs.respond(1);
    CHECK(pm.indexOf("Brand New") == -1);
}
