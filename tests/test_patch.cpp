#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <thread>
#include <atomic>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/ChordMemory.h"
#include "dsp/Params.h"
#include "dsp/VoiceManager.h"
#include "dsp/WaveBank.h"
#include "plugin/Patch.h"
#include "plugin/PluginProcessor.h"
#include "plugin/PresetManager.h"
#include "plugin/Settings.h"

using namespace racso;

namespace
{
// A fresh, empty temp folder that is removed again at scope exit.
struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_patch_test_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File dir;
};

juce::RangedAudioParameter* ranged(juce::AudioProcessorParameter* p)
{
    return dynamic_cast<juce::RangedAudioParameter*>(p);
}

bool isDiscrete(const juce::RangedAudioParameter& p)
{
    return dynamic_cast<const juce::AudioParameterChoice*>(&p) != nullptr
        || dynamic_cast<const juce::AudioParameterInt*>(&p) != nullptr
        || dynamic_cast<const juce::AudioParameterBool*>(&p) != nullptr;
}

void randomiseParams(juce::AudioProcessor& proc, uint32_t seed)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    for (auto* p : proc.getParameters())
        p->setValueNotifyingHost(u(rng));
}

void setParam(RacsoProcessor& proc, const juce::String& id, float denorm)
{
    auto* p = proc.apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(denorm));
}

float getParam(RacsoProcessor& proc, const juce::String& id)
{
    auto* p = proc.apvts.getParameter(id);
    REQUIRE(p != nullptr);
    return p->convertFrom0to1(p->getValue());
}

bool closeRel(float a, float b, float tol = 1e-6f)
{
    return std::abs(a - b) <= tol * std::max(1.0f, std::abs(a));
}

juce::String patchXmlString(int version, const juce::String& paramsXml)
{
    return "<?xml version=\"1.0\"?><RACsoPatch version=\"" + juce::String(version)
         + "\" name=\"Test\" category=\"Lead\" author=\"me\"><Params>" + paramsXml + "</Params></RACsoPatch>";
}

void render(RacsoProcessor& proc, int numSamples, int block, std::vector<float>* outL = nullptr,
            juce::MidiBuffer* firstMidi = nullptr)
{
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer empty;
    for (int done = 0; done < numSamples; done += block)
    {
        const int n = std::min(block, numSamples - done);
        buf.setSize(2, n, false, false, true);
        juce::MidiBuffer& midi = (done == 0 && firstMidi != nullptr) ? *firstMidi : empty;
        proc.processBlock(buf, midi);
        empty.clear();
        if (outL != nullptr)
            for (int i = 0; i < n; ++i)
                outL->push_back(buf.getSample(0, i));
    }
}
} // namespace

TEST_CASE("patch xml round trip", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    randomiseParams(proc, 1234u);

    std::mt19937 rng(99u);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    Patch src = capturePatch(proc.apvts, proc.waveBank(), proc.chordMemory(), "Round & \"Trip\" <1>", "Lead");
    src.author = "Tester";
    for (auto& slot : src.customHarmonics)
        for (auto& h : slot)
            h = u(rng);
    src.chordIntervals = { 0, 3, 7, 10, 14 };

    REQUIRE(src.params.size() == static_cast<size_t>(kParameterCount));

    const auto xml = patchToXml(src);
    REQUIRE(xml != nullptr);
    CHECK(xml->hasTagName("RACsoPatch"));
    CHECK(xml->getIntAttribute("version") == 1);

    // Through text, like a file on disk.
    const auto reparsed = juce::parseXML(xml->toString());
    REQUIRE(reparsed != nullptr);
    juce::String warning;
    const auto dst = patchFromXml(*reparsed, warning);
    REQUIRE(dst.has_value());
    CHECK(warning.isEmpty());
    CHECK(dst->name == src.name);
    CHECK(dst->category == "Lead");
    CHECK(dst->author == "Tester");
    CHECK(dst->formatVersion == 1);
    CHECK(dst->chordIntervals == src.chordIntervals);
    REQUIRE(dst->params.size() == src.params.size());

    for (auto* p : proc.getParameters())
    {
        auto* rp = ranged(p);
        REQUIRE(rp != nullptr);
        const auto it = dst->params.find(rp->paramID);
        REQUIRE(it != dst->params.end());
        const float want = src.params.at(rp->paramID);
        INFO(rp->paramID);
        if (isDiscrete(*rp))
            CHECK(it->second == want);
        else
            CHECK(closeRel(it->second, want));
    }
    for (size_t s = 0; s < src.customHarmonics.size(); ++s)
        for (size_t h = 0; h < src.customHarmonics[s].size(); ++h)
            CHECK(closeRel(dst->customHarmonics[s][h], src.customHarmonics[s][h]));
}

TEST_CASE("state round trip through processor", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor a(tmp.dir);
    REQUIRE(a.presets().size() >= 1);
    REQUIRE(a.presets().load(0)); // "Init"
    randomiseParams(a, 777u);     // tweaks on top of the loaded preset
    a.chordMemory().setIntervals({ 0, 4, 7 });
    auto harm = WaveBank::defaultCustomHarmonics();
    harm[2][5] = 0.625f;
    Patch withWave = capturePatch(a.apvts, a.waveBank(), a.chordMemory(), "x", "User");
    withWave.customHarmonics = harm;
    a.applyPatch(withWave); // same params, new wave recipe

    juce::MemoryBlock state;
    a.getStateInformation(state);
    REQUIRE(state.getSize() > 0);

    RacsoProcessor b(tmp.dir);
    b.setStateInformation(state.getData(), static_cast<int>(state.getSize()));

    const auto& pa = a.getParameters();
    const auto& pb = b.getParameters();
    REQUIRE(pa.size() == pb.size());
    for (int i = 0; i < pa.size(); ++i)
    {
        INFO(ranged(pa[i])->paramID);
        CHECK(std::abs(pa[i]->getValue() - pb[i]->getValue()) <= 1e-6f);
    }
    CHECK(b.presets().currentName() == "Init");
    CHECK(b.presets().current() == 0);
    CHECK(b.chordMemory().copyIntervals() == std::vector<int>{ 0, 4, 7 });
    CHECK(b.waveBank().customHarmonics()[2][5] == 0.625f);
}

TEST_CASE("malformed and future patches load safely", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);

    SECTION("garbage bytes")
    {
        std::vector<char> junk(4096);
        std::mt19937 rng(5u);
        for (auto& c : junk)
            c = static_cast<char>(rng() & 0xff);
        setParam(proc, pid::fltCutoff, 1500.0f);
        REQUIRE_NOTHROW(proc.setStateInformation(junk.data(), static_cast<int>(junk.size())));
        REQUIRE_NOTHROW(proc.setStateInformation(nullptr, 0));
        CHECK(std::abs(getParam(proc, pid::fltCutoff) - 1500.0f) < 1.0f); // untouched

        const auto parsed = juce::parseXML(juce::String::fromUTF8(junk.data(), static_cast<int>(junk.size())));
        if (parsed != nullptr)
        {
            juce::String w;
            CHECK_FALSE(patchFromXml(*parsed, w).has_value());
        }
    }

    SECTION("wrong root")
    {
        const auto xml = juce::parseXML("<SomethingElse version=\"1\"><Params/></SomethingElse>");
        REQUIRE(xml != nullptr);
        juce::String w;
        CHECK_FALSE(patchFromXml(*xml, w).has_value());
    }

    SECTION("future version: known IDs load, unknown ignored, warning set")
    {
        const auto xml = juce::parseXML(patchXmlString(
            9, "<P id=\"flt.cutoff\" v=\"1234\"/><P id=\"future.thing\" v=\"3\"/><P id=\"mix.ring\" v=\"nan\"/>"
               "<P id=\"mix.noise\" v=\"abc\"/>"));
        REQUIRE(xml != nullptr);
        juce::String w;
        const auto patch = patchFromXml(*xml, w);
        REQUIRE(patch.has_value());
        CHECK(w.isNotEmpty());
        CHECK(patch->formatVersion == 9);
        CHECK(patch->params.count("flt.cutoff") == 1);
        CHECK(patch->params.count("future.thing") == 0);
        CHECK(patch->params.count("mix.ring") == 0);  // non-finite value dropped
        CHECK(patch->params.count("mix.noise") == 0); // unparsable value dropped

        proc.applyPatch(*patch);
        CHECK(std::abs(getParam(proc, pid::fltCutoff) - 1234.0f) < 1.0f);
    }

    SECTION("missing params take their defaults")
    {
        auto* ring = proc.apvts.getParameter(pid::mixRing);
        ring->setValueNotifyingHost(ring->getDefaultValue() < 0.5f ? 0.9f : 0.1f);
        const auto xml = juce::parseXML(patchXmlString(1, "<P id=\"flt.cutoff\" v=\"800\"/>"));
        REQUIRE(xml != nullptr);
        juce::String w;
        const auto patch = patchFromXml(*xml, w);
        REQUIRE(patch.has_value());
        CHECK(w.isEmpty());
        proc.applyPatch(*patch);
        CHECK(ring->getValue() == ring->getDefaultValue());
        CHECK(std::abs(getParam(proc, pid::fltCutoff) - 800.0f) < 1.0f);
        // Missing <Waves> / <Chord>: default recipes, no chord.
        CHECK(proc.waveBank().customHarmonics() == WaveBank::defaultCustomHarmonics());
        CHECK(proc.chordMemory().copyIntervals().empty());
    }

    SECTION("bad waves and chord data are sanitised")
    {
        const auto xml = juce::parseXML(
            "<RACsoPatch version=\"1\" name=\"x\" category=\"Nonsense\"><Waves><W slot=\"0\" h=\"1 1\"/>"
            "<W slot=\"3\" h=\"0.5 inf -70 junk\"/><W slot=\"99\" h=\"1\"/></Waves>"
            "<Chord i=\"0 4 x 7 300 -2 1 2 3 5 6\"/></RACsoPatch>");
        REQUIRE(xml != nullptr);
        juce::String w;
        const auto patch = patchFromXml(*xml, w);
        REQUIRE(patch.has_value());
        CHECK(patch->category == "User");
        const auto defaults = WaveBank::defaultCustomHarmonics();
        CHECK(patch->customHarmonics[0] == defaults[0]);
        CHECK(patch->customHarmonics[2][0] == 0.5f); // peak <= 1: kept as it is
        CHECK(patch->customHarmonics[2][1] == 0.0f); // inf
        CHECK(patch->customHarmonics[2][2] == 0.0f); // negatives become 0
        CHECK(patch->customHarmonics[2][31] == 0.0f);
        CHECK(static_cast<int>(patch->chordIntervals.size()) <= ChordMemory::kMaxIntervals);
        for (int i : patch->chordIntervals)
            CHECK((i >= 0 && i <= 127));
    }
}

// Final review I2: a stored row whose peak exceeds 1 (older presets, other tools) is scaled to a peak
// of 1 with the same ratios instead of being clipped, so the editor shows it unclipped and the sound
// (peak-normalised tables) does not change.
TEST_CASE("patch rows with a peak above 1 load scaled to 1", "[patch]")
{
    const auto xml = juce::parseXML("<RACsoPatch version=\"1\" name=\"x\" category=\"Pad\"><Waves>"
                                    "<W slot=\"7\" h=\"1 2 0.5 40 -3\"/></Waves></RACsoPatch>");
    REQUIRE(xml != nullptr);
    juce::String w;
    const auto patch = patchFromXml(*xml, w);
    REQUIRE(patch.has_value());
    const auto& row = patch->customHarmonics[6];
    CHECK(row[3] == 1.0f);
    CHECK(std::abs(row[0] - 1.0f / 40.0f) < 1.0e-7f);
    CHECK(std::abs(row[1] - 2.0f / 40.0f) < 1.0e-7f);
    CHECK(std::abs(row[2] - 0.5f / 40.0f) < 1.0e-7f);
    CHECK(row[4] == 0.0f);
    for (size_t i = 5; i < row.size(); ++i)
        CHECK(row[i] == 0.0f);
}

TEST_CASE("init preset restores every default", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    REQUIRE(proc.presets().size() >= 1);
    CHECK(proc.presets().at(0).name == "Init");
    CHECK(proc.presets().at(0).factory);
    randomiseParams(proc, 42u);
    Patch odd = proc.capturePatch("odd", "User");
    odd.customHarmonics[0].fill(0.25f);
    odd.chordIntervals = { 0, 5 };
    proc.applyPatch(odd);
    REQUIRE(proc.presets().load(0));
    for (auto* p : proc.getParameters())
    {
        INFO(ranged(p)->paramID);
        CHECK(std::abs(p->getValue() - p->getDefaultValue()) <= 1e-6f);
    }
    CHECK(proc.waveBank().customHarmonics() == WaveBank::defaultCustomHarmonics());
    CHECK(proc.chordMemory().copyIntervals().empty());
    CHECK(proc.presets().lastWarning().isEmpty());
}

TEST_CASE("user preset save list delete", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    auto& pm = proc.presets();
    CHECK(pm.userFolder() == tmp.dir);
    const int nFactory = pm.size();
    REQUIRE(nFactory >= 1);

    REQUIRE(pm.saveUser("Zed", "Lead"));
    REQUIRE(pm.saveUser("Alpha", "Pad"));
    REQUIRE(pm.size() == nFactory + 2);
    CHECK(pm.at(nFactory).name == "Alpha");
    CHECK(pm.at(nFactory + 1).name == "Zed");
    CHECK_FALSE(pm.at(nFactory).factory);
    CHECK(pm.at(nFactory).category == "Pad");
    CHECK(pm.at(nFactory).file == tmp.dir.getChildFile("Alpha.racso"));
    CHECK(pm.indexOf("Zed") == nFactory + 1);
    CHECK(pm.indexOf("Nope") == -1);

    // A fresh manager on the same folder sees the same list.
    PresetManager other([](const Patch&) {}, [](const juce::String& n, const juce::String& c) {
        Patch p;
        p.name = n;
        p.category = c;
        return p;
    }, tmp.dir);
    other.scan();
    REQUIRE(other.size() == nFactory + 2);
    CHECK(other.at(nFactory + 1).name == "Zed");

    SECTION("rename")
    {
        REQUIRE(pm.renameUser(nFactory, "Beta"));
        CHECK(pm.at(nFactory).name == "Beta");
        CHECK(pm.at(nFactory + 1).name == "Zed");
        CHECK(tmp.dir.getChildFile("Beta.racso").existsAsFile());
        CHECK_FALSE(tmp.dir.getChildFile("Alpha.racso").existsAsFile());
        const auto xml = juce::parseXML(tmp.dir.getChildFile("Beta.racso"));
        REQUIRE(xml != nullptr);
        CHECK(xml->getStringAttribute("name") == "Beta");
        CHECK_FALSE(pm.renameUser(nFactory, "Zed")); // name taken
        CHECK_FALSE(pm.renameUser(0, "Hacked"));     // factory presets are read-only
        CHECK_FALSE(pm.renameUser(nFactory, "  "));  // empty name
    }

    SECTION("delete")
    {
        REQUIRE(pm.deleteUser(nFactory + 1));
        CHECK(pm.size() == nFactory + 1);
        CHECK_FALSE(tmp.dir.getChildFile("Zed.racso").exists());
        CHECK_FALSE(pm.deleteUser(0)); // factory
        CHECK_FALSE(pm.deleteUser(99));
        CHECK(pm.size() == nFactory + 1);
    }

    SECTION("load and next / previous")
    {
        setParam(proc, pid::fltCutoff, 640.0f);
        REQUIRE(pm.saveUser("Alpha", "Pad")); // overwrite
        setParam(proc, pid::fltCutoff, 9000.0f);
        REQUIRE(pm.load(pm.indexOf("Alpha")));
        CHECK(std::abs(getParam(proc, pid::fltCutoff) - 640.0f) < 1.0f);
        CHECK(pm.current() == nFactory);
        CHECK(pm.currentName() == "Alpha");
        pm.next();
        CHECK(pm.current() == nFactory + 1);
        pm.next();
        CHECK(pm.current() == 0); // wraps
        pm.previous();
        CHECK(pm.current() == nFactory + 1);
        CHECK_FALSE(pm.load(-1));
        CHECK_FALSE(pm.load(pm.size()));
    }

    SECTION("unwritable folder")
    {
        // A folder that cannot be created (its parent is a regular file).
        const auto blocker = tmp.dir.getChildFile("blocker.txt");
        REQUIRE(blocker.replaceWithText("x"));
        PresetManager ro([](const Patch&) {}, [](const juce::String& n, const juce::String& c) {
            Patch p;
            p.name = n;
            p.category = c;
            return p;
        }, blocker.getChildFile("Presets"));
        ro.scan();
        CHECK_FALSE(ro.saveUser("Nope", "User"));

        // A read-only existing preset cannot be overwritten.
        const auto zed = tmp.dir.getChildFile("Zed.racso");
        REQUIRE(zed.setReadOnly(true));
        CHECK_FALSE(pm.saveUser("Zed", "Lead"));
        zed.setReadOnly(false);
    }
}

TEST_CASE("program change maps factory then user", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    proc.prepareToPlay(48000.0, 256);
    auto& pm = proc.presets();
    const int nFactory = pm.size();

    setParam(proc, pid::fltCutoff, 500.0f);
    REQUIRE(pm.saveUser("A user", "User"));
    setParam(proc, pid::fltCutoff, 5000.0f);
    REQUIRE(pm.saveUser("B user", "User"));
    setParam(proc, pid::fltCutoff, 2000.0f);
    REQUIRE(pm.size() == nFactory + 2);

    // Program change N+1 arrives in processBlock; loading happens on the message thread.
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::programChange(1, nFactory + 1), 0);
    render(proc, 256, 256, nullptr, &midi);
    CHECK(std::abs(getParam(proc, pid::fltCutoff) - 2000.0f) < 1.0f); // not loaded on the audio thread
    proc.dispatchPendingProgramChange();
    CHECK(pm.current() == nFactory + 1);
    CHECK(std::abs(getParam(proc, pid::fltCutoff) - 5000.0f) < 1.0f);

    // Direct message-thread path, factory first.
    proc.handleProgramChange(nFactory);
    CHECK(pm.current() == nFactory);
    CHECK(std::abs(getParam(proc, pid::fltCutoff) - 500.0f) < 1.0f);
    proc.handleProgramChange(0);
    CHECK(pm.current() == 0);

    // Out of range: ignored.
    juce::MidiBuffer midi2;
    midi2.addEvent(juce::MidiMessage::programChange(1, nFactory + 2), 0);
    render(proc, 256, 256, nullptr, &midi2);
    proc.dispatchPendingProgramChange();
    CHECK(pm.current() == 0);
    proc.handleProgramChange(127);
    CHECK(pm.current() == 0);
}

TEST_CASE("patch load during sustained note is click-free", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    constexpr double sr = 48000.0;
    constexpr int block = 64;
    proc.prepareToPlay(sr, block);

    // A clearly different target patch: other waves, filter, envelopes.
    Patch other = capturePatch(proc.apvts, proc.waveBank(), proc.chordMemory(), "Other", "Lead");
    {
        RacsoProcessor scratch(tmp.dir);
        setParam(scratch, pid::osc1Wave, 2.0f);
        setParam(scratch, pid::osc2Wave, 1.0f);
        setParam(scratch, pid::fltCutoff, 12000.0f);
        setParam(scratch, pid::fltRes, 0.6f);
        setParam(scratch, pid::aenvAttack, 0.001f);
        setParam(scratch, pid::mixRing, 0.7f);
        other = capturePatch(scratch.apvts, scratch.waveBank(), scratch.chordMemory(), "Other", "Lead");
    }

    juce::MidiBuffer on;
    on.addEvent(juce::MidiMessage::noteOn(1, 48, 0.8f), 0);
    std::vector<float> pre;
    render(proc, static_cast<int>(sr * 0.5), block, &pre, &on); // sustain phase
    REQUIRE(proc.engine().voices().activeVoiceCount() > 0);

    float steadyMax = 0.0f;
    for (size_t i = pre.size() - 4800; i < pre.size(); ++i)
        steadyMax = std::max(steadyMax, std::abs(pre[i] - pre[i - 1]));
    INFO("steady-state max delta " << steadyMax);

    proc.applyPatch(other);

    std::vector<float> post;
    render(proc, static_cast<int>(sr * 0.010), block, &post);
    float prev = pre.back();
    float maxDelta = 0.0f;
    bool finite = true;
    for (float v : post)
    {
        finite = finite && std::isfinite(v);
        maxDelta = std::max(maxDelta, std::abs(v - prev));
        prev = v;
    }
    INFO("transition max delta " << maxDelta);
    CHECK(finite);
    CHECK(maxDelta < 0.1f);
    // Stricter than the absolute bound: the transition must be no steeper than the held note
    // itself (an unfaded cut of this note measures ~2.4x the steady-state delta).
    CHECK(maxDelta <= 1.5f * steadyMax + 0.005f);
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
    CHECK(std::abs(getParam(proc, pid::fltCutoff) - 12000.0f) < 2.0f);
}

namespace
{
// Holds a note on Custom 1 (both oscillators, open filter) and returns the steady-state max
// sample-to-sample delta of the last 100 ms.
float holdCustomNote(RacsoProcessor& proc, std::vector<float>& pre)
{
    setParam(proc, pid::osc1Wave, 4.0f); // Custom 1
    setParam(proc, pid::osc2Wave, 4.0f);
    auto* cutoff = proc.apvts.getParameter(pid::fltCutoff);
    cutoff->setValueNotifyingHost(1.0f); // fully open: table jumps would pass straight through
    auto* volume = proc.apvts.getParameter(pid::outVolume);
    volume->setValueNotifyingHost(1.0f);
    juce::MidiBuffer on;
    on.addEvent(juce::MidiMessage::noteOn(1, 48, 1.0f), 0);
    render(proc, 24000, 64, &pre, &on);
    float steadyMax = 0.0f, peak = 0.0f;
    for (size_t i = pre.size() - 4800; i < pre.size(); ++i)
    {
        steadyMax = std::max(steadyMax, std::abs(pre[i] - pre[i - 1]));
        peak = std::max(peak, std::abs(pre[i]));
    }
    // End the held phase near a waveform peak, so a swap without fade would be a large jump.
    for (int i = 0; i < 2000 && std::abs(pre.back()) < 0.8f * peak; ++i)
        render(proc, 1, 1, &pre);
    return steadyMax;
}

// Polarity-inverted recipes: the worst case for a table swap under a sounding voice (the
// waveform flips sign, so an unfaded swap jumps by twice the instantaneous value).
CustomWaveSet::Harmonics invertedRecipes(CustomWaveSet::Harmonics h)
{
    for (auto& slot : h)
        for (auto& v : slot)
            v = -v;
    return h;
}
} // namespace

TEST_CASE("patch load with different custom waves is click-free", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    proc.prepareToPlay(48000.0, 64);

    std::vector<float> pre;
    const float steadyMax = holdCustomNote(proc, pre);
    REQUIRE(proc.engine().voices().activeVoiceCount() > 0);
    const auto oldRecipes = proc.waveBank().custom()->harmonics;

    // Same parameters, only the custom wave recipes differ.
    Patch other = proc.capturePatch("Waves", "Lead");
    other.customHarmonics = invertedRecipes(oldRecipes);
    REQUIRE(other.customHarmonics != oldRecipes);
    proc.applyPatch(other);
    CHECK(proc.waveBank().custom()->harmonics == oldRecipes); // staged, not live
    CHECK(proc.waveBank().customHarmonics() == other.customHarmonics);

    std::vector<float> post;
    render(proc, 64, 64, &post);
    CHECK(proc.waveBank().custom()->harmonics == oldRecipes); // fading voices keep the old tables
    render(proc, 480 - 64, 64, &post);

    float prev = pre.back();
    float maxDelta = 0.0f;
    bool finite = true;
    for (float v : post)
    {
        finite = finite && std::isfinite(v);
        maxDelta = std::max(maxDelta, std::abs(v - prev));
        prev = v;
    }
    INFO("steady-state max delta " << steadyMax << ", transition max delta " << maxDelta);
    CHECK(finite);
    CHECK(maxDelta < 0.1f);
    CHECK(maxDelta <= 1.5f * steadyMax + 0.005f);
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
    CHECK(proc.waveBank().custom()->harmonics == other.customHarmonics); // live after the fade
    proc.waveBank().collectGarbage();
    CHECK(proc.waveBank().ownedSetCount() == 1);
}

TEST_CASE("rapid patch loads inside one audio block never free a set in use", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    proc.prepareToPlay(48000.0, 64);
    render(proc, 256, 64);
    auto& bank = proc.waveBank();

    // Simulate the audio thread being inside a block that holds the live set.
    bank.beginAudioBlock();
    const CustomWaveSet* held = bank.custom();
    const auto heldRecipes = held->harmonics;
    const int before = CustomWaveSet::liveCount();
    Patch p = proc.capturePatch("p", "User");
    for (int i = 0; i < 3; ++i)
    {
        p.customHarmonics[0][0] = 0.1f * static_cast<float>(i + 1);
        proc.applyPatch(p); // builds, collects, stages
        bank.collectGarbage();
    }
    CHECK(held->harmonics == heldRecipes); // still allocated and intact
    CHECK(bank.custom() == held);          // nothing went live behind the block's back
    CHECK(CustomWaveSet::liveCount() >= before + 1);
    bank.endAudioBlock();

    render(proc, 64 * 8, 64); // fade runs, then the newest staged set is committed
    CHECK(bank.custom()->harmonics[0][0] == 0.3f);
    bank.collectGarbage();
    CHECK(bank.ownedSetCount() == 1);
}

TEST_CASE("patch loads from another thread while audio renders stay safe", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    proc.prepareToPlay(48000.0, 64);
    std::vector<float> pre;
    holdCustomNote(proc, pre);

    std::atomic<bool> stop { false };
    std::atomic<bool> allFinite { true };
    std::atomic<int> blocks { 0 };
    std::thread audio([&] {
        juce::AudioBuffer<float> buf(2, 64);
        juce::MidiBuffer midi;
        int k = 0;
        while (!stop.load())
        {
            midi.clear();
            if (++k % 50 == 0) // keep notes coming so custom-wave voices exist across swaps
                midi.addEvent(juce::MidiMessage::noteOn(1, 40 + (k / 50) % 24, 0.8f), 0);
            proc.processBlock(buf, midi);
            for (int i = 0; i < 64; ++i)
                if (!std::isfinite(buf.getSample(0, i)) || std::abs(buf.getSample(0, i)) > 4.0f)
                    allFinite.store(false);
            blocks.fetch_add(1);
        }
    });

    std::mt19937 rng(3u);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    Patch p = proc.capturePatch("p", "User");
    for (int i = 0; i < 40; ++i)
    {
        for (auto& slot : p.customHarmonics)
            for (auto& h : slot)
                h = u(rng);
        proc.applyPatch(p);
        proc.waveBank().collectGarbage();
        if (i % 3 == 0)
            std::this_thread::yield();
    }
    const auto last = p.customHarmonics;
    const int target = blocks.load() + 20;
    while (blocks.load() < target)
        std::this_thread::yield();
    stop.store(true);
    audio.join();

    CHECK(allFinite.load());
    CHECK(proc.waveBank().custom()->harmonics == last);
    proc.waveBank().collectGarbage();
    CHECK(proc.waveBank().ownedSetCount() == 1);
}

TEST_CASE("settings persist typed values", "[patch][settings]")
{
    TempDir tmp;
    const auto f = tmp.dir.getChildFile("sub").getChildFile("settings.xml");
    CHECK(Settings::file().getFileName() == "settings.xml");
    CHECK(Settings::file().getParentDirectory().getFileName() == "RACso");
    {
        Settings s(f);
        CHECK(s.get("missing", 7).equals(juce::var(7)));
        s.set("zoom", 1.25);
        s.set("count", 3);
        s.set("dark", true);
        s.set("lastPreset", "Init & <friends>");
        s.save();
    }
    REQUIRE(f.existsAsFile());
    {
        Settings s(f);
        CHECK(static_cast<double>(s.get("zoom", 0.0)) == 1.25);
        CHECK(s.get("count", 0).isInt());
        CHECK(static_cast<int>(s.get("count", 0)) == 3);
        CHECK(static_cast<bool>(s.get("dark", false)));
        CHECK(s.get("lastPreset", "").toString() == "Init & <friends>");
    }
    REQUIRE(f.replaceWithText("this is <<< not xml"));
    {
        Settings s(f);
        CHECK(static_cast<int>(s.get("count", 11)) == 11);
    }
}

// Final review I1: while the host bypasses the plug-in its MIDI never reaches the engine. Notes
// released during the bypass must not be left hanging (frozen, then resuming with a click and never
// releasing) when the host un-bypasses, and stale FX tails must not resume either.
TEST_CASE("host bypass mid-chord leaves no stuck notes", "[patch][bypass]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    constexpr int block = 256;
    proc.prepareToPlay(48000.0, block);

    juce::MidiBuffer chord;
    for (const int n : { 60, 64, 67 })
        chord.addEvent(juce::MidiMessage::noteOn(1, n, 0.9f), 0);
    render(proc, 24000, block, nullptr, &chord);
    REQUIRE(proc.engine().voices().activeVoiceCount() > 0);

    // Bypassed: the chord is released while the host feeds processBlockBypassed.
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer offs;
    for (const int n : { 60, 64, 67 })
        offs.addEvent(juce::MidiMessage::noteOff(1, n), 10);
    proc.processBlockBypassed(buf, offs);
    juce::MidiBuffer none;
    for (int b = 0; b < 20; ++b)
        proc.processBlockBypassed(buf, none);

    // Un-bypassed: every voice is released at once (none keeps sounding or frozen).
    std::vector<float> out;
    render(proc, 9600, block, &out);
    CHECK(proc.engine().voices().activeVoiceCount() == 0);
    CHECK(proc.engine().voices().soundingNoteCount() == 0);
    float last = 0.0f;
    for (size_t i = out.size() - 480; i < out.size(); ++i)
        last = std::max(last, std::abs(out[i]));
    CHECK(last < 1.0e-4f); // silent again (-80 dB)

    // The synth still plays normally afterwards.
    juce::MidiBuffer again;
    again.addEvent(juce::MidiMessage::noteOn(1, 62, 0.9f), 0);
    std::vector<float> next;
    render(proc, 4800, block, &next, &again);
    CHECK(proc.engine().voices().activeVoiceCount() > 0);
    float peak = 0.0f;
    for (const float v : next)
        peak = std::max(peak, std::abs(v));
    CHECK(peak > 0.01f);
}

TEST_CASE("host bypass does not replay a stale reverb tail", "[patch][bypass]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    constexpr int block = 256;
    proc.prepareToPlay(48000.0, block);
    setParam(proc, pid::reverbOn, 1.0f);
    setParam(proc, pid::reverbDecay, 8.0f);
    setParam(proc, pid::reverbMix, 0.5f);
    setParam(proc, pid::aenvRelease, 0.02f);

    // A short note, then the voices are long gone but the reverb is still ringing.
    juce::MidiBuffer on;
    on.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 0);
    on.addEvent(juce::MidiMessage::noteOff(1, 60), 4800);
    render(proc, 9600, block, nullptr, &on);
    std::vector<float> ringing;
    render(proc, 9600, block, &ringing);
    REQUIRE(proc.engine().voices().activeVoiceCount() == 0);
    float before = 0.0f;
    for (size_t i = ringing.size() - 4800; i < ringing.size(); ++i)
        before = std::max(before, std::abs(ringing[i]));
    INFO("reverb tail before the bypass " << before);
    REQUIRE(before > 1.0e-3f);

    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer none;
    for (int b = 0; b < 20; ++b)
        proc.processBlockBypassed(buf, none);

    std::vector<float> out;
    render(proc, 4800, block, &out);
    float after = 0.0f;
    for (const float v : out)
        after = std::max(after, std::abs(v));
    INFO("max |out| after un-bypass " << after);
    CHECK(after < 1.0e-5f);
}

// Final review M2: the host is told how long the sound can ring after the last note.
TEST_CASE("tail length reflects release reverb and delay", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    setParam(proc, pid::aenvRelease, 0.25f);
    setParam(proc, pid::reverbOn, 0.0f);
    setParam(proc, pid::delayOn, 0.0f);
    CHECK(proc.getTailLengthSeconds() == Catch::Approx(0.25).margin(1.0e-3));

    setParam(proc, pid::reverbOn, 1.0f);
    setParam(proc, pid::reverbDecay, 8.0f);
    CHECK(proc.getTailLengthSeconds() == Catch::Approx(8.25).margin(1.0e-3));

    setParam(proc, pid::reverbOn, 0.0f);
    setParam(proc, pid::delayOn, 1.0f);
    setParam(proc, pid::delaySync, 0.0f);
    setParam(proc, pid::delayTimeL, 0.5f);
    setParam(proc, pid::delayTimeR, 0.25f);
    setParam(proc, pid::delayFeedback, 0.5f);
    // 0.5 s x (1 + 10 repeats to -60 dB) + release.
    CHECK(proc.getTailLengthSeconds() == Catch::Approx(5.75).margin(1.0e-3));
    setParam(proc, pid::delayFeedback, 0.0f);
    CHECK(proc.getTailLengthSeconds() == Catch::Approx(0.75).margin(1.0e-3)); // a single repeat

    setParam(proc, pid::reverbOn, 1.0f);
    setParam(proc, pid::reverbDecay, 20.0f);
    setParam(proc, pid::aenvRelease, 20.0f);
    CHECK(proc.getTailLengthSeconds() == Catch::Approx(30.0)); // capped
}

// Final review M5: recalling a state whose preset name is not in the bank must not keep the previous
// preset's category; the recalled patch's own category is used.
TEST_CASE("state recall of an unknown preset name takes the patch's category", "[patch]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);
    int bass = -1;
    for (int i = 0; i < proc.presets().size() && bass < 0; ++i)
        if (proc.presets().at(i).category == "Bass")
            bass = i;
    REQUIRE(bass >= 0);
    REQUIRE(proc.presets().load(bass));
    REQUIRE(proc.presets().currentCategory() == "Bass");

    const auto xml = patchToXml(proc.capturePatch("Not In The Bank", "Lead"));
    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary(*xml, state);
    proc.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(proc.presets().current() == -1);
    CHECK(proc.presets().currentName() == "Not In The Bank");
    CHECK(proc.presets().currentCategory() == "Lead");

    REQUIRE(proc.presets().load(bass));
    proc.presets().setCurrentByName("Also Unknown");
    CHECK(proc.presets().currentCategory().isEmpty());
}
