#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

#include "dsp/VoiceManager.h"
#include "dsp/WaveBank.h"

using namespace racso;

namespace
{
constexpr double kRate = 48000.0;

const WaveBank& bank()
{
    static WaveBank b;
    return b;
}

// Open saw, instant attack, full sustain, 0.1 s release.
VoiceParams patch()
{
    VoiceParams p;
    p.wave[0] = p.wave[1] = Waveform::Saw;
    p.balance = 0.0f;
    p.fmode = FilterMode::LP12;
    p.cutoffHz = 20000.0f;
    p.aenv.attack = 0.001f;
    p.aenv.decay = 0.1f;
    p.aenv.sustain = 1.0f;
    p.aenv.release = 0.1f;
    return p;
}

struct Energy
{
    double l = 0.0, r = 0.0;
    float peak = 0.0f;
};

// Renders `seconds` in blocks of `block` samples (render adds, so the buffers are cleared).
Energy run(VoiceManager& vm, const VoiceParams& p, double seconds, int block = 64, const float* lfo = nullptr)
{
    juce::ScopedNoDenormals noDenormals;
    Energy e;
    std::vector<float> l(static_cast<size_t>(block)), r(static_cast<size_t>(block));
    const int total = static_cast<int>(kRate * seconds);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min(block, total - pos);
        std::fill(l.begin(), l.end(), 0.0f);
        std::fill(r.begin(), r.end(), 0.0f);
        vm.render(l.data(), r.data(), n, p, lfo);
        for (int i = 0; i < n; ++i)
        {
            e.l += static_cast<double>(l[static_cast<size_t>(i)]) * l[static_cast<size_t>(i)];
            e.r += static_cast<double>(r[static_cast<size_t>(i)]) * r[static_cast<size_t>(i)];
            e.peak = std::max({ e.peak, std::abs(l[static_cast<size_t>(i)]), std::abs(r[static_cast<size_t>(i)]) });
        }
    }
    return e;
}

// VoiceManager is large (64 voices): keep it off the stack, as the engine will.
std::unique_ptr<VoiceManager> make(const VoiceConfig& cfg)
{
    auto vm = std::make_unique<VoiceManager>();
    vm->prepare(kRate, &bank());
    vm->configure(cfg);
    return vm;
}

VoiceConfig polyCfg(int poly, int unison = 1)
{
    VoiceConfig c;
    c.mode = PlayMode::Poly;
    c.polyphony = poly;
    c.unison = unison;
    return c;
}

std::vector<const Voice*> activeVoices(const VoiceManager& vm)
{
    std::vector<const Voice*> out;
    for (int i = 0; i < VoiceManager::kVoiceStorage; ++i)
        if (vm.voice(i).active())
            out.push_back(&vm.voice(i));
    return out;
}

const Voice* oneActive(const VoiceManager& vm)
{
    const auto v = activeVoices(vm);
    REQUIRE(v.size() == 1);
    return v[0];
}
} // namespace

TEST_CASE("poly limit respected", "[voicemanager]")
{
    auto vm = make(polyCfg(4));
    for (int n = 60; n < 66; ++n)
        vm->noteOn(n, 1.0f);
    REQUIRE(vm->soundingNoteCount() == 4);
    REQUIRE_FALSE(vm->hasNote(60));
    REQUIRE_FALSE(vm->hasNote(61));
    for (int n = 62; n < 66; ++n)
        REQUIRE(vm->hasNote(n));
}

TEST_CASE("unison stacks voices", "[voicemanager]")
{
    auto vm = make(polyCfg(2, 4));
    vm->noteOn(60, 1.0f);
    vm->noteOn(64, 1.0f);
    REQUIRE(vm->activeVoiceCount() == 8);
    REQUIRE(vm->soundingNoteCount() == 2);
}

TEST_CASE("unison shrinks when pool exceeded", "[voicemanager]")
{
    auto vm = make(polyCfg(16, 8));
    for (int n = 40; n < 56; ++n)
        vm->noteOn(n, 1.0f);
    REQUIRE(vm->activeVoiceCount() <= kVoicePool);
    REQUIRE(vm->activeVoiceCount() == 32); // 16 notes x 2 voices
    REQUIRE(vm->soundingNoteCount() == 16);
    for (int n = 40; n < 56; ++n)
        REQUIRE(vm->hasNote(n));
}

TEST_CASE("stealing prefers released then quietest", "[voicemanager]")
{
    const VoiceParams p = patch();
    SECTION("released note goes first")
    {
        auto vm = make(polyCfg(2));
        vm->noteOn(60, 1.0f); // A
        vm->noteOn(64, 1.0f); // B
        run(*vm, p, 0.05);
        vm->noteOff(60);
        run(*vm, p, 0.02); // A in release, still audible
        vm->noteOn(67, 1.0f); // C
        REQUIRE_FALSE(vm->hasNote(60));
        REQUIRE(vm->hasNote(64));
        REQUIRE(vm->hasNote(67));
        REQUIRE(vm->soundingNoteCount() == 2);
    }
    SECTION("the note released longest ago goes first")
    {
        auto vm = make(polyCfg(3));
        vm->noteOn(60, 1.0f);
        vm->noteOn(62, 1.0f);
        vm->noteOn(64, 1.0f);
        run(*vm, p, 0.05);
        vm->noteOff(62);
        vm->noteOff(60); // released later, but 62 was released first
        run(*vm, p, 0.01);
        vm->noteOn(67, 1.0f);
        REQUIRE_FALSE(vm->hasNote(62));
        REQUIRE(vm->hasNote(60));
        REQUIRE(vm->hasNote(64));
    }
    SECTION("no released note: the quietest goes")
    {
        VoiceParams q = p;
        q.velAmp = 1.0f;
        auto vm = make(polyCfg(2));
        vm->noteOn(60, 1.0f);
        vm->noteOn(64, 0.2f); // quieter
        run(*vm, q, 0.05);
        vm->noteOn(67, 1.0f);
        REQUIRE(vm->hasNote(60));
        REQUIRE_FALSE(vm->hasNote(64));
        REQUIRE(vm->hasNote(67));
    }
}

TEST_CASE("steal fades instead of cutting", "[voicemanager]")
{
    const VoiceParams p = patch();
    auto vm = make(polyCfg(1));
    vm->noteOn(60, 1.0f);
    run(*vm, p, 0.05);
    vm->noteOn(64, 1.0f);
    REQUIRE(vm->soundingNoteCount() == 1);
    REQUIRE(vm->activeVoiceCount() == 2); // the stolen voice is still fading out
    run(*vm, p, 0.02);
    REQUIRE(vm->activeVoiceCount() == 1);
}

TEST_CASE("mono last note priority", "[voicemanager]")
{
    const VoiceParams p = patch();
    VoiceConfig c;
    c.mode = PlayMode::Mono;
    auto vm = make(c);
    vm->noteOn(60, 1.0f);
    vm->noteOn(64, 1.0f);
    run(*vm, p, 0.05);
    REQUIRE(oneActive(*vm)->currentPitch() == 64.0f);
    vm->noteOff(64);
    run(*vm, p, 0.05);
    REQUIRE(oneActive(*vm)->currentPitch() == 60.0f);

    SECTION("middle key released keeps the top")
    {
        vm->noteOn(64, 1.0f);
        vm->noteOn(67, 1.0f);
        vm->noteOff(64);
        run(*vm, p, 0.02);
        REQUIRE(oneActive(*vm)->currentPitch() == 67.0f);
        vm->noteOff(67);
        run(*vm, p, 0.02);
        REQUIRE(oneActive(*vm)->currentPitch() == 60.0f);
        vm->noteOff(60);
        run(*vm, p, 0.5);
        REQUIRE(vm->activeVoiceCount() == 0);
    }
}

TEST_CASE("mono legato does not retrigger, non-legato does", "[voicemanager]")
{
    VoiceParams p = patch();
    p.aenv.attack = 0.01f;
    p.aenv.decay = 0.05f;
    p.aenv.sustain = 0.5f; // the level sits at 0.5 unless the envelope restarts
    p.aenv.release = 0.3f;
    for (const bool legato : { true, false })
    {
        CAPTURE(legato);
        VoiceConfig c;
        c.mode = PlayMode::Mono;
        c.legato = legato;
        auto vm = make(c);
        vm->noteOn(60, 1.0f);
        run(*vm, p, 0.5); // settled in sustain
        REQUIRE(std::abs(oneActive(*vm)->level() - 0.5f) < 0.02f);
        vm->noteOn(64, 1.0f);
        run(*vm, p, 0.006);
        REQUIRE(oneActive(*vm)->currentPitch() == 64.0f);
        if (legato)
            REQUIRE(oneActive(*vm)->level() < 0.52f);
        else
            REQUIRE(oneActive(*vm)->level() > 0.7f); // attack restarted from the current level
    }
}

TEST_CASE("mono legato retriggers when no key is held", "[voicemanager]")
{
    VoiceParams p = patch();
    p.aenv.sustain = 0.5f;
    p.aenv.release = 1.0f; // long tail
    VoiceConfig c;
    c.mode = PlayMode::Mono;
    c.legato = true;
    auto vm = make(c);
    vm->noteOn(60, 1.0f);
    run(*vm, p, 0.5);
    vm->noteOff(60);
    run(*vm, p, 0.05); // in release, key up
    vm->noteOn(64, 1.0f);
    run(*vm, p, 0.003);
    REQUIRE(oneActive(*vm)->level() > 0.8f); // retriggered, not released
}

TEST_CASE("duo assigns low and high", "[voicemanager]")
{
    const VoiceParams p = patch();
    VoiceConfig c;
    c.mode = PlayMode::Duo;
    auto vm = make(c);

    vm->noteOn(55, 1.0f);
    run(*vm, p, 0.02);
    REQUIRE(oneActive(*vm)->oscPitch(0) == 55.0f);
    REQUIRE(oneActive(*vm)->oscPitch(1) == 55.0f);

    vm->noteOn(48, 1.0f);
    vm->noteOn(60, 1.0f); // 48, 55, 60 held
    run(*vm, p, 0.02);
    REQUIRE(oneActive(*vm)->oscPitch(0) == 48.0f);
    REQUIRE(oneActive(*vm)->oscPitch(1) == 60.0f);

    vm->noteOff(48);
    run(*vm, p, 0.02);
    REQUIRE(oneActive(*vm)->oscPitch(0) == 55.0f);
    REQUIRE(oneActive(*vm)->oscPitch(1) == 60.0f);

    vm->noteOff(55);
    run(*vm, p, 0.02);
    REQUIRE(oneActive(*vm)->oscPitch(0) == 60.0f);
    REQUIRE(oneActive(*vm)->oscPitch(1) == 60.0f);
}

TEST_CASE("duo osc pitches glide", "[voicemanager]")
{
    const VoiceParams p = patch();
    VoiceConfig c;
    c.mode = PlayMode::Duo;
    c.glideMode = GlideMode::Always;
    c.glideTime = 0.1f;
    auto vm = make(c);
    vm->noteOn(48, 1.0f);
    run(*vm, p, 0.2);
    vm->noteOn(60, 1.0f); // low stays 48, high glides 48 -> 60
    run(*vm, p, 0.05);
    const float mid = oneActive(*vm)->oscPitch(1);
    REQUIRE(mid > 48.5f);
    REQUIRE(mid < 59.5f);
    REQUIRE(oneActive(*vm)->oscPitch(0) == 48.0f);
    run(*vm, p, 0.06);
    REQUIRE(std::abs(oneActive(*vm)->oscPitch(1) - 60.0f) < 0.05f);
}

TEST_CASE("glide reaches target in time", "[voicemanager]")
{
    const VoiceParams p = patch();
    VoiceConfig c;
    c.mode = PlayMode::Mono;
    c.glideMode = GlideMode::Always;
    c.glideTime = 0.1f;
    c.glideType = GlideType::Time;
    auto vm = make(c);
    vm->noteOn(60, 1.0f);
    run(*vm, p, 0.2);
    vm->noteOn(72, 1.0f);
    run(*vm, p, 0.05);
    const float mid = oneActive(*vm)->currentPitch();
    REQUIRE(mid > 60.0f);
    REQUIRE(mid < 72.0f);
    run(*vm, p, 0.06); // 0.11 s after the note
    REQUIRE(std::abs(oneActive(*vm)->currentPitch() - 72.0f) <= 0.05f);
}

TEST_CASE("glide rate mode scales with distance", "[voicemanager]")
{
    const VoiceParams p = patch();
    VoiceConfig c;
    c.mode = PlayMode::Mono;
    c.glideMode = GlideMode::Always;
    c.glideTime = 0.2f; // seconds per octave
    c.glideType = GlideType::Rate;
    auto vm = make(c);
    vm->noteOn(60, 1.0f);
    run(*vm, p, 0.05);
    vm->noteOn(66, 1.0f); // half an octave: 0.1 s
    run(*vm, p, 0.11);
    REQUIRE(std::abs(oneActive(*vm)->currentPitch() - 66.0f) <= 0.05f);
}

TEST_CASE("glide off jumps, always glides from silence, legato only when a key is held", "[voicemanager]")
{
    const VoiceParams p = patch();
    VoiceConfig c;
    c.mode = PlayMode::Mono;
    c.glideTime = 0.2f;

    SECTION("off")
    {
        c.glideMode = GlideMode::Off;
        auto vm = make(c);
        vm->noteOn(60, 1.0f);
        vm->noteOn(72, 1.0f);
        run(*vm, p, 0.01);
        REQUIRE(oneActive(*vm)->currentPitch() == 72.0f);
    }
    SECTION("always glides even after the previous note ended")
    {
        c.glideMode = GlideMode::Always;
        auto vm = make(c);
        vm->noteOn(60, 1.0f);
        run(*vm, p, 0.05);
        vm->noteOff(60);
        run(*vm, p, 0.5); // fully silent
        REQUIRE(vm->activeVoiceCount() == 0);
        vm->noteOn(72, 1.0f);
        run(*vm, p, 0.05);
        const float pitch = oneActive(*vm)->currentPitch();
        REQUIRE(pitch > 60.0f);
        REQUIRE(pitch < 72.0f);
    }
    SECTION("legato: no glide when the previous key was released")
    {
        c.glideMode = GlideMode::Legato;
        auto vm = make(c);
        vm->noteOn(60, 1.0f);
        run(*vm, p, 0.05);
        vm->noteOff(60);
        run(*vm, p, 0.01);
        vm->noteOn(72, 1.0f); // note 60 is in its release tail, but the key is up
        run(*vm, p, 0.01);
        REQUIRE(oneActive(*vm)->currentPitch() == 72.0f);
    }
    SECTION("legato: glide when the previous key is held")
    {
        c.glideMode = GlideMode::Legato;
        auto vm = make(c);
        vm->noteOn(60, 1.0f);
        run(*vm, p, 0.05);
        vm->noteOn(72, 1.0f);
        run(*vm, p, 0.05);
        const float pitch = oneActive(*vm)->currentPitch();
        REQUIRE(pitch > 60.0f);
        REQUIRE(pitch < 72.0f);
    }
}

TEST_CASE("poly notes glide from the last played note", "[voicemanager]")
{
    const VoiceParams p = patch();
    VoiceConfig c = polyCfg(4);
    c.glideMode = GlideMode::Always;
    c.glideTime = 0.2f;
    auto vm = make(c);
    vm->noteOn(60, 1.0f);
    run(*vm, p, 0.3);
    vm->noteOn(72, 1.0f);
    run(*vm, p, 0.05);
    for (const Voice* v : activeVoices(*vm))
    {
        if (v->note() == 72)
        {
            REQUIRE(v->currentPitch() > 60.0f);
            REQUIRE(v->currentPitch() < 72.0f);
        }
        else
            REQUIRE(v->currentPitch() == 60.0f);
    }
}

TEST_CASE("unison detune and glide spread are symmetric", "[voicemanager]")
{
    const VoiceParams p = patch();
    VoiceConfig c = polyCfg(1, 3);
    c.uniDetuneCents = 40.0f;
    auto vm = make(c);
    vm->noteOn(60, 1.0f);
    run(*vm, p, 0.02);
    std::vector<float> pitches;
    for (const Voice* v : activeVoices(*vm))
        pitches.push_back(v->currentPitch());
    REQUIRE(pitches.size() == 3);
    std::sort(pitches.begin(), pitches.end());
    REQUIRE(std::abs(pitches[0] - 59.8f) < 1e-4f);
    REQUIRE(std::abs(pitches[1] - 60.0f) < 1e-4f);
    REQUIRE(std::abs(pitches[2] - 60.2f) < 1e-4f);

    // Glide spread: the voice tuned lowest (k = 0) glides 1 - 0.5 * spread times as long, the
    // highest 1 + 0.5 * spread. With spread 1 and a 0.2 s glide: 0.1 s and 0.3 s.
    VoiceConfig g = polyCfg(2, 2);
    g.glideMode = GlideMode::Always;
    g.glideTime = 0.2f;
    g.glideSpread = 1.0f;
    g.uniDetuneCents = 0.0f;
    auto vg = make(g);
    vg->noteOn(60, 1.0f);
    run(*vg, p, 0.5);
    vg->noteOn(72, 1.0f);
    run(*vg, p, 0.15);
    std::vector<float> now;
    for (const Voice* v : activeVoices(*vg))
        if (v->note() == 72)
            now.push_back(v->currentPitch());
    REQUIRE(now.size() == 2);
    std::sort(now.begin(), now.end());
    REQUIRE(std::abs(now[1] - 72.0f) < 0.05f); // the short glide has arrived
    REQUIRE(now[0] < 71.0f);                    // the long one has not
    run(*vg, p, 0.2);
    for (const Voice* v : activeVoices(*vg))
        REQUIRE(std::abs(v->currentPitch() - (v->note() == 72 ? 72.0f : 60.0f)) < 0.05f);
}

TEST_CASE("unison pan spread and pan modes", "[voicemanager]")
{
    const VoiceParams p = patch();
    SECTION("alternate mode swings successive notes either side")
    {
        VoiceConfig c = polyCfg(2);
        c.panMode = PanMode::Alternate;
        auto vm = make(c);
        vm->noteOn(60, 1.0f);
        const Energy a = run(*vm, p, 0.1);
        vm->allSoundOff();
        run(*vm, p, 0.02);
        vm->noteOn(60, 1.0f);
        const Energy b = run(*vm, p, 0.1);
        REQUIRE(a.l > a.r * 1.5);
        REQUIRE(b.r > b.l * 1.5);
    }
    SECTION("centre mode with one voice is balanced")
    {
        auto vm = make(polyCfg(2));
        vm->noteOn(60, 1.0f);
        const Energy e = run(*vm, p, 0.1);
        REQUIRE(std::abs(e.l - e.r) < 0.01 * e.l);
    }
    SECTION("unison spread pans the stack wide but symmetric")
    {
        VoiceConfig c = polyCfg(1, 2);
        c.uniSpread = 1.0f; // two voices hard left / hard right
        c.uniDetuneCents = 0.0f;
        auto vm = make(c);
        vm->noteOn(60, 1.0f);
        const Energy e = run(*vm, p, 0.1);
        REQUIRE(e.l > 0.0);
        REQUIRE(std::abs(e.l - e.r) < 0.1 * e.l);
    }
    SECTION("spread mode varies per note and stays within +-0.7")
    {
        VoiceConfig c = polyCfg(8);
        c.panMode = PanMode::Spread;
        auto vm = make(c);
        double minRatio = 1e9, maxRatio = 0.0;
        for (int n = 0; n < 8; ++n)
        {
            vm->noteOn(40 + n, 1.0f);
            const Energy e = run(*vm, p, 0.05);
            vm->allSoundOff();
            run(*vm, p, 0.02);
            const double ratio = e.l / e.r;
            minRatio = std::min(minRatio, ratio);
            maxRatio = std::max(maxRatio, ratio);
        }
        REQUIRE(maxRatio > minRatio * 1.2); // not all centred
        REQUIRE(maxRatio < 12.0);           // pan 0.7 is nowhere near hard-panned
        REQUIRE(minRatio > 1.0 / 12.0);
    }
}

TEST_CASE("free-running LFOs get a distinct random sequence per voice", "[voicemanager]")
{
    VoiceParams p = patch();
    p.lfo[0].wave = LfoWave::SampleHold;
    p.lfo[0].retrig = false; // free-running: keeps the sequence seeded at prepare()
    p.lfo[0].poly = true;
    auto vm = make(polyCfg(4));
    run(*vm, p, 0.01); // idle render publishes the retrig flag
    vm->noteOn(60, 1.0f);
    vm->noteOn(62, 1.0f);
    vm->noteOn(64, 1.0f);
    run(*vm, p, 0.05);
    const auto v = activeVoices(*vm);
    REQUIRE(v.size() == 3);
    REQUIRE(v[0]->lfoValue(0) != v[1]->lfoValue(0));
    REQUIRE(v[1]->lfoValue(0) != v[2]->lfoValue(0));
    REQUIRE(v[0]->lfoValue(0) != v[2]->lfoValue(0));
}

TEST_CASE("sustain pedal holds notes", "[voicemanager]")
{
    const VoiceParams p = patch();
    SECTION("poly")
    {
        auto vm = make(polyCfg(4));
        vm->noteOn(60, 1.0f);
        vm->sustain(true);
        vm->noteOff(60);
        run(*vm, p, 0.5); // far longer than the release
        REQUIRE(vm->soundingNoteCount() == 1);
        REQUIRE(vm->activeVoiceCount() == 1);
        vm->sustain(false);
        run(*vm, p, 0.05);
        REQUIRE(vm->activeVoiceCount() == 1); // releasing
        REQUIRE(oneActive(*vm)->level() < 0.9f);
        run(*vm, p, 0.3);
        REQUIRE(vm->activeVoiceCount() == 0);
    }
    SECTION("re-pressed key is no longer sustained")
    {
        auto vm = make(polyCfg(4));
        vm->sustain(true);
        vm->noteOn(60, 1.0f);
        vm->noteOff(60);
        vm->noteOn(60, 1.0f); // pressed again while the pedal is down
        vm->sustain(false);   // key is still down: must keep sounding
        run(*vm, p, 0.5);
        REQUIRE(vm->activeVoiceCount() == 1);
        REQUIRE(vm->soundingNoteCount() == 1);
        vm->noteOff(60);
        run(*vm, p, 0.5);
        REQUIRE(vm->activeVoiceCount() == 0);
    }
    SECTION("mono")
    {
        VoiceConfig c;
        c.mode = PlayMode::Mono;
        auto vm = make(c);
        vm->noteOn(60, 1.0f);
        vm->sustain(true);
        vm->noteOff(60);
        run(*vm, p, 0.5);
        REQUIRE(vm->activeVoiceCount() == 1);
        vm->sustain(false);
        run(*vm, p, 0.5);
        REQUIRE(vm->activeVoiceCount() == 0);
    }
}

TEST_CASE("midi edge cases leave no stuck voices", "[voicemanager]")
{
    const VoiceParams p = patch(); // release 0.1 s
    struct Setup
    {
        PlayMode mode;
        int poly;
        int unison;
        bool legato;
    };
    for (const Setup s : { Setup{ PlayMode::Poly, 4, 1, false }, Setup{ PlayMode::Poly, 4, 3, false },
                           Setup{ PlayMode::Mono, 1, 2, false }, Setup{ PlayMode::Mono, 1, 1, true },
                           Setup{ PlayMode::Duo, 1, 1, false }, Setup{ PlayMode::Duo, 1, 2, true } })
    {
        CAPTURE(static_cast<int>(s.mode), s.poly, s.unison, s.legato);
        VoiceConfig c = polyCfg(s.poly, s.unison);
        c.mode = s.mode;
        c.legato = s.legato;

        SECTION("note-off with no note-on")
        {
            auto vm = make(c);
            vm->noteOff(50);
            vm->noteOff(127);
            vm->noteOff(0);
            REQUIRE(vm->activeVoiceCount() == 0);
            run(*vm, p, 0.1);
            REQUIRE(vm->activeVoiceCount() == 0);
        }
        SECTION("note-on twice, one note-off")
        {
            auto vm = make(c);
            vm->noteOn(60, 1.0f);
            run(*vm, p, 0.02);
            vm->noteOn(60, 0.8f);
            vm->noteOff(60);
            run(*vm, p, 2.0);
            REQUIRE(vm->activeVoiceCount() == 0);
        }
        SECTION("velocity-0 note-on is a note-off")
        {
            auto vm = make(c);
            vm->noteOn(62, 0.0f); // nothing to release
            REQUIRE(vm->activeVoiceCount() == 0);
            vm->noteOn(62, 1.0f);
            run(*vm, p, 0.02);
            vm->noteOn(62, 0.0f);
            run(*vm, p, 2.0);
            REQUIRE(vm->activeVoiceCount() == 0);
        }
        SECTION("sustain held while exceeding polyphony, then released")
        {
            auto vm = make(c);
            vm->sustain(true);
            for (int n = 70; n < 78; ++n)
            {
                vm->noteOn(n, 1.0f);
                run(*vm, p, 0.01);
            }
            for (int n = 70; n < 78; ++n)
                vm->noteOff(n);
            run(*vm, p, 0.3);
            REQUIRE(vm->activeVoiceCount() > 0);
            vm->sustain(false);
            run(*vm, p, 2.0);
            REQUIRE(vm->activeVoiceCount() == 0);
        }
        SECTION("all notes off")
        {
            auto vm = make(c);
            for (int n = 50; n < 58; ++n)
                vm->noteOn(n, 1.0f);
            run(*vm, p, 0.05);
            vm->allNotesOff();
            run(*vm, p, 2.0);
            REQUIRE(vm->activeVoiceCount() == 0);
            // keys physically held at the time of CC123 must not wedge later playing
            vm->noteOn(60, 1.0f);
            vm->noteOff(60);
            run(*vm, p, 2.0);
            REQUIRE(vm->activeVoiceCount() == 0);
        }
        SECTION("all notes off with the pedal down")
        {
            auto vm = make(c);
            vm->sustain(true);
            vm->noteOn(60, 1.0f);
            vm->noteOff(60);
            vm->allNotesOff();
            run(*vm, p, 2.0);
            REQUIRE(vm->activeVoiceCount() == 0);
        }
        SECTION("all sound off")
        {
            auto vm = make(c);
            for (int n = 50; n < 58; ++n)
                vm->noteOn(n, 1.0f);
            run(*vm, p, 0.05);
            vm->allSoundOff();
            run(*vm, p, 0.02);
            REQUIRE(vm->activeVoiceCount() == 0);
            REQUIRE(vm->soundingNoteCount() == 0);
        }
        SECTION("hammering with random keys, then everything released")
        {
            auto vm = make(c);
            uint32_t rng = 12345u;
            auto next = [&rng] { rng = rng * 1664525u + 1013904223u; return rng >> 8; };
            for (int i = 0; i < 400; ++i)
            {
                const int key = 40 + static_cast<int>(next() % 12);
                switch (next() % 6)
                {
                    case 0: case 1: case 2: vm->noteOn(key, 0.3f + 0.7f * static_cast<float>(next() % 100) / 100.0f); break;
                    case 3: vm->noteOff(key); break;
                    case 4: vm->sustain((next() & 1u) != 0u); break;
                    default: vm->noteOn(key, 0.0f); break;
                }
                run(*vm, p, 0.003, 1 + static_cast<int>(next() % 70));
            }
            vm->sustain(false);
            for (int key = 0; key < 128; ++key)
                vm->noteOff(key);
            run(*vm, p, 2.0);
            REQUIRE(vm->activeVoiceCount() == 0);
        }
    }
}

TEST_CASE("configure every block does not disturb sounding notes", "[voicemanager]")
{
    const VoiceParams p = patch();
    VoiceConfig c = polyCfg(4, 2);
    auto vm = make(c);
    vm->noteOn(60, 1.0f);
    vm->noteOn(64, 1.0f);
    for (int i = 0; i < 20; ++i)
    {
        vm->configure(c);
        run(*vm, p, 0.01);
    }
    REQUIRE(vm->soundingNoteCount() == 2);
    REQUIRE(vm->activeVoiceCount() == 4);

    SECTION("changing unison only affects new notes")
    {
        c.unison = 4;
        vm->configure(c);
        REQUIRE(vm->activeVoiceCount() == 4);
        vm->noteOn(67, 1.0f);
        REQUIRE(vm->activeVoiceCount() == 8);
    }
    SECTION("reducing polyphony steals the oldest")
    {
        c.polyphony = 1;
        vm->configure(c);
        REQUIRE(vm->soundingNoteCount() == 1);
        REQUIRE_FALSE(vm->hasNote(60));
        REQUIRE(vm->hasNote(64));
        run(*vm, p, 0.02);
        REQUIRE(vm->activeVoiceCount() == 2);
    }
    SECTION("mode change silences")
    {
        c.mode = PlayMode::Mono;
        vm->configure(c);
        run(*vm, p, 0.02);
        REQUIRE(vm->activeVoiceCount() == 0);
        vm->noteOn(60, 1.0f);
        REQUIRE(vm->soundingNoteCount() == 1);
    }
}

TEST_CASE("manager output is finite and bounded at any block size", "[voicemanager]")
{
    const VoiceParams p = patch();
    for (const int block : { 1, 7, 64, 333 })
    {
        VoiceConfig c = polyCfg(8, 3);
        c.uniDetuneCents = 30.0f;
        c.uniSpread = 0.6f;
        auto vm = make(c);
        for (int n = 48; n < 60; ++n) // exceeds polyphony: steals
            vm->noteOn(n, 0.9f);
        const Energy e = run(*vm, p, 0.2, block);
        REQUIRE(e.l > 0.0);
        REQUIRE(e.peak < 8.0f);
        REQUIRE(std::isfinite(e.l));
    }
}

TEST_CASE("notes started since the last render are not stolen as the quietest", "[voicemanager]")
{
    const VoiceParams p = patch();
    auto vm = make(polyCfg(3));
    for (int n = 60; n < 63; ++n)
        vm->noteOn(n, 1.0f);
    run(*vm, p, 0.1); // full of settled held notes

    // A chord arrives within one block, before any render.
    vm->noteOn(72, 1.0f);
    vm->noteOn(76, 1.0f);
    vm->noteOn(79, 1.0f);
    REQUIRE(vm->soundingNoteCount() == 3);
    for (int n = 60; n < 63; ++n)
        REQUIRE_FALSE(vm->hasNote(n)); // exactly the three older notes were stolen
    for (const int n : { 72, 76, 79 })
        REQUIRE(vm->hasNote(n));
    run(*vm, p, 0.1);
    REQUIRE(vm->soundingNoteCount() == 3);
    for (const int n : { 72, 76, 79 })
        REQUIRE(vm->hasNote(n));

    SECTION("slow-attack young note survives a new note over a settled one")
    {
        VoiceParams slow = p;
        slow.aenv.attack = 0.5f;
        auto v2 = make(polyCfg(2));
        v2->noteOn(60, 1.0f);
        run(*v2, p, 0.1); // settled (fast attack patch)
        v2->noteOn(64, 1.0f);
        run(*v2, slow, 0.005); // 64 started, no level yet
        v2->noteOn(67, 1.0f);
        REQUIRE(v2->hasNote(64)); // protected
        REQUIRE_FALSE(v2->hasNote(60));
    }
}

TEST_CASE("owned voices never exceed the pool when the config changes", "[voicemanager]")
{
    const VoiceParams p = patch();
    VoiceConfig c = polyCfg(4, 8);
    auto vm = make(c);
    for (int n = 60; n < 64; ++n)
        vm->noteOn(n, 1.0f);
    REQUIRE(vm->ownedVoiceCount() == 32);
    run(*vm, p, 0.05);

    c = polyCfg(16, 2);
    vm->configure(c);
    for (int n = 70; n < 82; ++n)
    {
        vm->noteOn(n, 1.0f);
        REQUIRE(vm->ownedVoiceCount() <= kVoicePool);
        REQUIRE(vm->hasNote(n));
        run(*vm, p, 0.002);
    }
    REQUIRE(vm->ownedVoiceCount() <= kVoicePool);
    REQUIRE(vm->soundingNoteCount() >= 1);
    run(*vm, p, 0.05);
    for (int n = 70; n < 82; ++n)
        REQUIRE(vm->hasNote(n)); // the old 8-voice notes made room, not the new ones
    // 12 new notes x 2 voices = 24: only one old 8-voice note (the newest) still fits.
    for (int n = 60; n < 63; ++n)
        REQUIRE_FALSE(vm->hasNote(n));
    REQUIRE(vm->hasNote(63));
    REQUIRE(vm->ownedVoiceCount() == 32);
}
