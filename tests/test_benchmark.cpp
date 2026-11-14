#include <catch2/catch_test_macros.hpp>

#include <cstdio>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "dsp/Choices.h"
#include "dsp/Params.h"
#include "plugin/OfflineRender.h"
#include "plugin/PluginProcessor.h"

using namespace racso;

namespace
{
struct TempDir
{
    TempDir()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_bench_test_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempDir() { dir.deleteRecursively(); }
    juce::File dir;
};

void set(RacsoProcessor& proc, const juce::String& id, float denorm)
{
    auto* p = proc.apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(denorm));
}
} // namespace

// Hidden: timing is only meaningful in Release. Run explicitly:
//   build/tests/Release/racso_tests.exe "[benchmark]"
TEST_CASE("benchmark worst case under budget", "[.benchmark]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    TempDir tmp;
    RacsoProcessor proc(tmp.dir);

    // 16 voices, unison 1, every FX on, and the per-voice paths that cost the most: both
    // oscillators (one a morphing custom wave, one synced pulse), ring + noise, a driven
    // two-stage filter with separation whose cutoff moves every sample (poly LFO + repeating
    // filter envelope), and a few matrix routings.
    set(proc, pid::voiceMode, static_cast<float>(PlayMode::Poly));
    set(proc, pid::voicePoly, 16.0f);
    set(proc, pid::voiceUnison, 1.0f);
    set(proc, pid::osc1Wave, static_cast<float>(Waveform::Custom3));
    set(proc, pid::osc1Shape, 0.4f);
    set(proc, pid::osc2Wave, static_cast<float>(Waveform::Pulse));
    set(proc, pid::osc2Sync, 1.0f);
    set(proc, pid::mixRing, 0.3f);
    set(proc, pid::mixNoise, 0.2f);
    set(proc, pid::fltMode, static_cast<float>(FilterMode::BP));
    set(proc, pid::fltSep, 1.5f);
    set(proc, pid::fltDrive, 8.0f);
    set(proc, pid::fltRes, 0.5f);
    set(proc, pid::fltLfoAmt, 0.4f);
    set(proc, pid::fenvRepeat, 1.0f);
    set(proc, pid::mod(1, "src"), static_cast<float>(ModSrc::Lfo2));
    set(proc, pid::mod(1, "dst"), static_cast<float>(ModDst::Osc1Shape));
    set(proc, pid::mod(1, "amt"), 0.5f);
    set(proc, pid::mod(2, "src"), static_cast<float>(ModSrc::ModEnv));
    set(proc, pid::mod(2, "dst"), static_cast<float>(ModDst::Osc2PW));
    set(proc, pid::mod(2, "amt"), 0.3f);
    set(proc, pid::chorusOn, 1.0f);
    set(proc, pid::chorusMode, static_cast<float>(ChorusMode::Four));
    set(proc, pid::delayOn, 1.0f);
    set(proc, pid::reverbOn, 1.0f);
    set(proc, pid::outVolume, -18.0f);

    RenderOptions opts;
    opts.notes.clear();
    for (int i = 0; i < 16; ++i)
        opts.notes.push_back(40 + i * 3);
    opts.seconds = 10.0;
    opts.sampleRate = 48000.0;
    opts.blockSize = 256;
    opts.holdFraction = 1.0; // all 16 notes sound for the whole 10 s

    const auto st = renderNotes(proc, opts);
    const double ratio = st.processSeconds / opts.seconds;
    std::printf("benchmark: 16 voices, all FX, 48 kHz / 256: %.3f s for %.1f s of audio -> ratio %.4f (budget 0.15)\n",
                st.processSeconds, opts.seconds, ratio);
    CHECK(proc.engine().voices().activeVoiceCount() == 16);
    CHECK(st.nonFinite == 0);
    CHECK(ratio < 0.15);
}
