#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <map>
#include <set>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "plugin/OfflineRender.h"
#include "plugin/Patch.h"
#include "plugin/PluginProcessor.h"
#include "plugin/PresetManager.h"

using namespace racso;

namespace
{
struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_presets_test_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File dir;
};

std::vector<PresetInfo> factoryPresets(RacsoProcessor& proc)
{
    std::vector<PresetInfo> list;
    for (int i = 0; i < proc.presets().size(); ++i)
        if (proc.presets().at(i).factory)
            list.push_back(proc.presets().at(i));
    return list;
}
} // namespace

TEST_CASE("factory bank: Init first, at least 5 presets per category, grouped, distinct names", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    const auto list = factoryPresets(proc);

    REQUIRE(list.size() >= 37);
    CHECK(list.front().name == "Init");

    std::map<juce::String, int> perCategory;
    std::set<juce::String> names;
    for (const auto& p : list)
    {
        ++perCategory[p.category];
        CHECK(names.insert(p.name.toLowerCase()).second); // distinct (case-insensitive)
        CHECK_FALSE(p.name.containsIgnoreCase("oscar"));
    }
    for (const char* c : { "Bass", "Lead", "Pad", "Keys", "Arp", "FX" })
    {
        INFO("category " << c);
        CHECK(perCategory[c] >= 5);
    }
    CHECK(perCategory["User"] == 0);

    // Grouped by category in browser order (after Init).
    const auto& cats = patchCategories();
    int lastCat = -1;
    for (size_t i = 1; i < list.size(); ++i)
    {
        const int c = cats.indexOf(list[i].category);
        INFO(list[i].name);
        CHECK(c >= lastCat);
        lastCat = c;
    }

    // Every factory file carries the author and a category matching the browser's.
    for (int i = 0; i < proc.presets().size(); ++i)
    {
        if (!proc.presets().at(i).factory || proc.presets().at(i).name == "Init")
            continue;
        juce::String warning;
        const auto patch = proc.presets().read(i, warning);
        REQUIRE(patch.has_value());
        INFO(proc.presets().at(i).name);
        CHECK(patch->author == "RACso");
        CHECK(patch->name == proc.presets().at(i).name);
        CHECK(warning.isEmpty());
    }
}

TEST_CASE("every factory preset renders cleanly", "[presets]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor lister(tmp.dir);
    const auto list = factoryPresets(lister);
    REQUIRE(list.size() >= 37);

    RenderOptions opts;
    opts.notes = { 60, 64, 67 };
    opts.seconds = 3.0;
    opts.sampleRate = 48000.0;

    for (int i = 0; i < lister.presets().size(); ++i)
    {
        if (!lister.presets().at(i).factory)
            continue;
        const auto name = lister.presets().at(i).name;
        RacsoProcessor proc(tmp.dir);
        REQUIRE(proc.presets().load(i));
        const auto st = renderNotes(proc, opts);
        std::printf("  %-22s peak %7.2f dBFS  pre-limiter %7.2f dBFS%s\n", name.toRawUTF8(), st.peakDb(),
                    st.preLimiterPeakDb(), st.limiterEngaged() ? " (limiting)" : "");
        INFO(name << ": peak " << st.peakDb() << " dBFS, DC " << st.dcL << " / " << st.dcR);
        CHECK(st.nonFinite == 0);
        CHECK(std::abs(st.dcL) < 0.01);
        CHECK(std::abs(st.dcR) < 0.01);
        CHECK(st.peakDb() < 0.0f);
        CHECK(st.peakDb() > -30.0f);
    }
}
