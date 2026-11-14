// Task 15: the harmonic editor overlay and the processor's background table builder.
//   build/tests/Debug/racso_tests.exe "[harmonic]"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cmath>
#include <thread>

#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/Choices.h"
#include "dsp/Params.h"
#include "dsp/WaveBank.h"
#include "plugin/Patch.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"
#include "ui/popovers/HarmonicEditor.h"
#include "ui/sections/OscSection.h"
#include "ui/widgets/WaveDisplay.h"

using namespace racso;

namespace
{
using Row = std::array<float, kCustomHarmonics>;

struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_harmonic_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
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

// Polls until the processor's builder has nothing pending or running (or the timeout expires).
bool waitForBuilds(RacsoProcessor& proc, int timeoutMs = 500)
{
    const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
    while (juce::Time::getMillisecondCounterHiRes() < end)
    {
        if (proc.harmonicBuildsIdle())
            return true;
        juce::Thread::sleep(1);
    }
    return proc.harmonicBuildsIdle();
}

float mip0Peak(const WaveTable& t)
{
    float peak = 0.0f;
    for (int i = 0; i < kTableSize; ++i)
        peak = std::max(peak, std::abs(t.mip[0][static_cast<size_t>(i)]));
    return peak;
}

juce::MouseEvent mouseAt(juce::Component& c, juce::Point<float> pos, juce::Point<float> downPos)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys::leftButtonModifier,
                            juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, downPos, now, 1,
                            pos != downPos);
}

Row ramp(float base)
{
    Row r {};
    for (int n = 0; n < kCustomHarmonics; ++n)
        r[static_cast<size_t>(n)] = base / static_cast<float>(n + 1);
    return r;
}
} // namespace

TEST_CASE("drawing updates harmonics and table", "[harmonic]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    HarmonicEditor editor(proc, 1);
    editor.setSize(HarmonicEditor::kPrefW, HarmonicEditor::kPrefH);

    const int slot = editor.slot();
    REQUIRE(slot == 0); // OSC 1 starts on Saw: a basic wave opens slot 1
    const auto before = proc.waveBank().custom()->tables[static_cast<size_t>(slot)].mip[0];

    // One press on bar 1 and one drag event straight to bar 4, both at the very top (full height):
    // bars 2 and 3 are filled in by interpolation.
    const auto b0 = editor.barBounds(0).toFloat();
    const auto b3 = editor.barBounds(3).toFloat();
    const juce::Point<float> down(b0.getCentreX(), b0.getY());
    const juce::Point<float> to(b3.getCentreX(), b3.getY());
    editor.mouseDown(mouseAt(editor, down, down));
    editor.mouseDrag(mouseAt(editor, to, down));
    editor.mouseUp(mouseAt(editor, to, down));

    for (int i = 0; i < 4; ++i)
        CHECK(editor.bars()[static_cast<size_t>(i)] == Catch::Approx(1.0f).margin(1.0e-3));

    REQUIRE(waitForBuilds(proc));
    const auto* set = proc.waveBank().custom();
    for (int i = 0; i < 4; ++i)
        CHECK(set->harmonics[static_cast<size_t>(slot)][static_cast<size_t>(i)] == Catch::Approx(1.0f).margin(1.0e-3));
    CHECK(set->tables[static_cast<size_t>(slot)].mip[0] != before);
    // The table really is the one for the new recipe.
    const auto expected = buildTable(customSpectrum(set->harmonics[static_cast<size_t>(slot)]));
    CHECK(set->tables[static_cast<size_t>(slot)].mip[0] == expected.mip[0]);
}

TEST_CASE("rapid edits coalesce", "[harmonic]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    const int buildsBefore = proc.harmonicBuildCount();

    // 200 edits spread evenly over 100 ms.
    Row h = ramp(1.0f);
    const double start = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 200; ++i)
    {
        while (juce::Time::getMillisecondCounterHiRes() < start + i * 0.5)
            std::this_thread::yield();
        h[1] = static_cast<float>(i) / 199.0f;
        proc.setCustomHarmonics(2, h);
    }
    REQUIRE(waitForBuilds(proc, 2000));

    const int builds = proc.harmonicBuildCount() - buildsBefore;
    CHECK(builds >= 1);
    CHECK(builds <= 10);

    const auto* set = proc.waveBank().custom();
    CHECK(set->harmonics[2] == h);
    CHECK(set->tables[2].mip[0] == buildTable(customSpectrum(h)).mip[0]);
}

TEST_CASE("audio thread never sees a partially built table", "[harmonic]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    auto& bank = proc.waveBank();

    std::atomic<bool> stop { false };
    std::atomic<int> observedSets { 0 }, badSets { 0 }, blocks { 0 };
    std::thread render([&]
    {
        const CustomWaveSet* last = nullptr;
        while (!stop.load())
        {
            // The engine's access pattern: custom() is only loaded and used inside a block bracket.
            const WaveBank::AudioBlockScope block(bank);
            const CustomWaveSet* set = bank.custom();
            if (set != last)
            {
                ++observedSets;
                for (const auto& table : set->tables)
                {
                    const float peak = mip0Peak(table);
                    if (!(peak >= 0.99f && peak <= 1.0f))
                        ++badSets;
                }
                last = set;
            }
            ++blocks;
        }
    });

    // 100 publishes through the editor's path, each waited for; garbage is collected meanwhile.
    const int buildsBefore = proc.harmonicBuildCount();
    for (int i = 0; i < 100; ++i)
    {
        proc.setCustomHarmonics(i % kNumCustomWaves, ramp(0.2f + 0.008f * static_cast<float>(i)));
        REQUIRE(waitForBuilds(proc, 2000));
        bank.collectGarbage();
    }
    stop = true;
    render.join();

    CHECK(proc.harmonicBuildCount() - buildsBefore == 100);
    CHECK(observedSets.load() > 1);
    CHECK(badSets.load() == 0);
    CHECK(blocks.load() > 100);
    // Retirement still works: everything superseded is gone after a quiet collect.
    bank.collectGarbage();
    CHECK(bank.ownedSetCount() == 1);
}

TEST_CASE("quickly editing two slots keeps both edits", "[harmonic]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    const Row a = ramp(0.3f), b = ramp(0.7f);
    proc.setCustomHarmonics(0, a); // may already be building when the next edit arrives
    proc.setCustomHarmonics(5, b);
    CHECK(proc.editableCustomHarmonics()[0] == a);
    CHECK(proc.editableCustomHarmonics()[5] == b);
    REQUIRE(waitForBuilds(proc));
    const auto* set = proc.waveBank().custom();
    CHECK(set->harmonics[0] == a);
    CHECK(set->harmonics[5] == b);
    CHECK(set->harmonics[3] == WaveBank::defaultCustomHarmonics()[3]);
}

TEST_CASE("edits and patch loads: the latest action wins", "[harmonic]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);

    Patch patch = proc.capturePatch("Test", "User");
    for (size_t s = 0; s < patch.customHarmonics.size(); ++s)
        patch.customHarmonics[s] = ramp(0.1f * static_cast<float>(s + 1));

    SECTION("a patch loaded after an edit replaces the edit")
    {
        proc.setCustomHarmonics(1, ramp(0.95f));
        proc.applyPatch(patch); // staged while the edit may still be building
        REQUIRE(waitForBuilds(proc));
        CHECK(proc.waveBank().customHarmonics() == patch.customHarmonics);
        CHECK(proc.editableCustomHarmonics() == patch.customHarmonics);
    }

    SECTION("an edit made after a patch load applies on top of the patch, at once")
    {
        proc.applyPatch(patch); // staged: goes live after the patch fade
        const Row edit = ramp(0.95f);
        proc.setCustomHarmonics(1, edit);
        REQUIRE(waitForBuilds(proc));
        auto expected = patch.customHarmonics;
        expected[1] = edit;
        // Live immediately (no fade / commit needed), and the staged patch set is superseded.
        CHECK(proc.waveBank().custom()->harmonics == expected);
        CHECK_FALSE(proc.waveBank().hasPending());
    }
}

TEST_CASE("harmonic editor opens on the oscillator's slot and never changes the wave", "[harmonic]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    setParam(proc, pid::osc2Wave, static_cast<float>(Waveform::Custom3));
    const float waveBefore = proc.apvts.getRawParameterValue(pid::osc2Wave)->load();

    HarmonicEditor editor(proc, 2);
    editor.setSize(HarmonicEditor::kPrefW, HarmonicEditor::kPrefH);
    CHECK(editor.slot() == 2);
    CHECK(editor.bars() == WaveBank::defaultCustomHarmonics()[2]);

    editor.setSlot(6);
    editor.applyPreset(HarmonicEditor::Preset::Square);
    REQUIRE(waitForBuilds(proc));
    CHECK(proc.waveBank().custom()->harmonics[6] == editor.bars());
    CHECK(proc.apvts.getRawParameterValue(pid::osc2Wave)->load() == waveBefore);
    CHECK(proc.waveBank().custom()->harmonics[2] == WaveBank::defaultCustomHarmonics()[2]);
}

TEST_CASE("harmonic editor presets, copy / paste and clear", "[harmonic]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    HarmonicEditor editor(proc, 1);
    editor.setSize(HarmonicEditor::kPrefW, HarmonicEditor::kPrefH);

    for (int p = 0; p < static_cast<int>(HarmonicEditor::Preset::Count); ++p)
    {
        editor.applyPreset(static_cast<HarmonicEditor::Preset>(p));
        const auto& bars = editor.bars();
        CHECK(*std::max_element(bars.begin(), bars.end()) == Catch::Approx(1.0f)); // peak-normalised
        CHECK(*std::min_element(bars.begin(), bars.end()) >= 0.0f);
    }
    editor.applyPreset(HarmonicEditor::Preset::Sine);
    for (int i = 1; i < kCustomHarmonics; ++i)
        CHECK(editor.bars()[static_cast<size_t>(i)] == 0.0f);

    editor.applyPreset(HarmonicEditor::Preset::Organ);
    const Row organ = editor.bars();
    editor.copy();
    editor.setSlot(4);
    CHECK(editor.bars() != organ);
    editor.paste();
    CHECK(editor.bars() == organ);

    editor.clear();
    for (const float v : editor.bars())
        CHECK(v == 0.0f);
    REQUIRE(waitForBuilds(proc));
    CHECK(proc.waveBank().custom()->harmonics[4] == Row {});
    CHECK(proc.waveBank().custom()->harmonics[0] == organ);
    // The preview follows the bars: silent after Clear.
    for (const float v : editor.preview())
        CHECK(v == 0.0f);
}

TEST_CASE("clicking a wave display opens the harmonic overlay for that oscillator", "[harmonic][ui]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    setParam(proc, pid::osc2Wave, static_cast<float>(Waveform::Custom5));
    RacsoEditor editor(proc, tmp.dir.getChildFile("settings.xml"));
    CHECK(editor.harmonicEditor() == nullptr);

    std::vector<OscSection*> oscs;
    std::function<void(juce::Component&)> collect = [&](juce::Component& c)
    {
        if (auto* o = dynamic_cast<OscSection*>(&c))
            oscs.push_back(o);
        for (auto* child : c.getChildren())
            collect(*child);
    };
    collect(editor.panel());
    REQUIRE(oscs.size() == 2);
    auto& display = oscs[1]->waveDisplay();
    const auto centre = display.getLocalBounds().getCentre().toFloat();
    display.mouseUp(mouseAt(display, centre, centre));

    auto* overlay = editor.harmonicEditor();
    REQUIRE(overlay != nullptr);
    CHECK(overlay->isVisible());
    CHECK(overlay->oscIndex() == 2);
    CHECK(overlay->slot() == 4);
    CHECK(editor.panel().isParentOf(overlay)); // inside the scaled panel, not a separate window

    overlay->close();
    CHECK(editor.harmonicEditor() == nullptr);
}

// Final review I2: the default recipes (and so Init and the factory bank) peak at exactly 1, so a
// touch on one bar never clips the rest of the row.
TEST_CASE("default custom recipes peak at exactly 1", "[harmonic]")
{
    for (const auto& row : WaveBank::defaultCustomHarmonics())
    {
        float peak = 0.0f;
        for (const float v : row)
        {
            CHECK(v >= 0.0f);
            peak = std::max(peak, v);
        }
        CHECK(peak == 1.0f);
    }
}

TEST_CASE("touching one bar changes only that harmonic in every default slot", "[harmonic]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    HarmonicEditor editor(proc, 1);
    editor.setSize(HarmonicEditor::kPrefW, HarmonicEditor::kPrefH);

    for (int slot = 0; slot < kNumCustomWaves; ++slot)
    {
        INFO("slot " << slot + 1);
        editor.setSlot(slot);
        const auto before = proc.editableCustomHarmonics()[static_cast<size_t>(slot)];
        // One click half-way up bar 11.
        const auto b = editor.barBounds(10).toFloat();
        const juce::Point<float> at(b.getCentreX(), b.getCentreY());
        editor.mouseDown(mouseAt(editor, at, at));
        editor.mouseUp(mouseAt(editor, at, at));
        const auto after = proc.editableCustomHarmonics()[static_cast<size_t>(slot)];
        for (size_t i = 0; i < after.size(); ++i)
            if (i != 10)
                CHECK(after[i] == before[i]);
        CHECK(after[10] == Catch::Approx(0.5f).margin(0.02f));
    }
    REQUIRE(waitForBuilds(proc));
}

TEST_CASE("a recipe with a peak above 1 is scaled to 1, not clipped", "[harmonic]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    Row loud = ramp(2.0f); // peak 2 at harmonic 1
    loud[5] = -0.3f;       // negatives become 0
    proc.setCustomHarmonics(3, loud);
    const auto row = proc.editableCustomHarmonics()[3];
    CHECK(row[0] == 1.0f);
    CHECK(row[5] == 0.0f);
    for (size_t i = 1; i < row.size(); ++i)
        if (i != 5)
            CHECK(row[i] == Catch::Approx(loud[i] / 2.0f).epsilon(1.0e-6));
    REQUIRE(waitForBuilds(proc));
}

namespace
{
struct ChangeCounter final : juce::AudioProcessorListener
{
    int nonParameterChanges = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override
    {
        if (d.nonParameterStateChanged)
            ++nonParameterChanges;
    }
};
} // namespace

// Final review I5: harmonic edits change the saved state without touching a parameter, so the host
// must be told (otherwise it may close the project without asking to save).
TEST_CASE("harmonic edits notify the host of a non-parameter state change", "[harmonic]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    ChangeCounter counter;
    proc.addListener(&counter);
    proc.setCustomHarmonics(2, ramp(0.7f));
    CHECK(counter.nonParameterChanges == 1);
    proc.setCustomHarmonics(5, ramp(0.4f));
    CHECK(counter.nonParameterChanges == 2);
    proc.removeListener(&counter);
    REQUIRE(waitForBuilds(proc));
}
