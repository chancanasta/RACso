#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

#include <juce_audio_basics/juce_audio_basics.h>

#include "TestProcessor.h"
#include "dsp/Arpeggiator.h"
#include "dsp/ChordMemory.h"
#include "dsp/Engine.h"
#include "dsp/ParamSnapshot.h"
#include "dsp/Params.h"
#include "dsp/VoiceManager.h"

using namespace racso;

namespace
{
constexpr double kSr = 48000.0;

struct TimedEvent
{
    double t; // absolute sample time
    int note;
    float vel;
    bool on;
};

// Drives an Arpeggiator over `total` samples in blocks of `block`, advancing the host play head
// like a host would. Collects absolute-time events.
struct ArpRun
{
    Arpeggiator arp;
    ArpParams p;
    HostTransport host { false, 120.0, 0.0 };
    double pos = 0.0;
    std::vector<ArpEvent> out;
    std::vector<TimedEvent> events;

    ArpRun()
    {
        arp.prepare(kSr);
        arp.reset();
        out.reserve(64);
        p.on = true;
        p.sync = true;
        p.div = Division::Div1_16;
        p.gate = 0.5f;
    }

    void run(int total, int block)
    {
        for (int done = 0; done < total; done += block)
        {
            const int n = std::min(block, total - done);
            arp.process(n, p, host, pos, out);
            for (const auto& e : out)
            {
                REQUIRE(e.offset >= 0);
                REQUIRE(e.offset < n);
                events.push_back({ pos + e.offset, e.note, e.vel, e.on });
            }
            if (host.playing)
                host.ppqPosition += n * host.bpm / 60.0 / kSr;
            pos += n;
        }
    }

    std::vector<int> onNotes() const
    {
        std::vector<int> v;
        for (const auto& e : events)
            if (e.on)
                v.push_back(e.note);
        return v;
    }

    std::vector<double> onTimes() const
    {
        std::vector<double> v;
        for (const auto& e : events)
            if (e.on)
                v.push_back(e.t);
        return v;
    }

    int balance() const
    {
        int b = 0;
        for (const auto& e : events)
            b += e.on ? 1 : -1;
        return b;
    }
};
} // namespace

TEST_CASE("arp up order across octaves", "[arp]")
{
    ArpRun r;
    r.p.mode = ArpMode::Up;
    r.p.octaves = 2;
    r.arp.noteOn(67, 0.8f); // played out of order: Up sorts by pitch
    r.arp.noteOn(60, 0.8f);
    r.arp.noteOn(64, 0.8f);
    r.run(6000 * 8, 480);
    const auto n = r.onNotes();
    const std::vector<int> expect { 60, 64, 67, 72, 76, 79, 60 };
    REQUIRE(n.size() >= expect.size());
    for (size_t i = 0; i < expect.size(); ++i)
        CHECK(n[i] == expect[i]);
}

TEST_CASE("arp down and order modes", "[arp]")
{
    SECTION("down")
    {
        ArpRun r;
        r.p.mode = ArpMode::Down;
        r.arp.noteOn(60, 1.0f);
        r.arp.noteOn(64, 1.0f);
        r.arp.noteOn(67, 1.0f);
        r.run(6000 * 5, 480);
        const auto n = r.onNotes();
        REQUIRE(n.size() >= 4);
        CHECK(n[0] == 67);
        CHECK(n[1] == 64);
        CHECK(n[2] == 60);
        CHECK(n[3] == 67);
    }
    SECTION("order")
    {
        ArpRun r;
        r.p.mode = ArpMode::Order;
        r.arp.noteOn(67, 1.0f);
        r.arp.noteOn(60, 1.0f);
        r.arp.noteOn(64, 1.0f);
        r.run(6000 * 5, 480);
        const auto n = r.onNotes();
        REQUIRE(n.size() >= 4);
        CHECK(n[0] == 67);
        CHECK(n[1] == 60);
        CHECK(n[2] == 64);
        CHECK(n[3] == 67);
    }
}

TEST_CASE("arp updown does not repeat ends", "[arp]")
{
    ArpRun r;
    r.p.mode = ArpMode::UpDown;
    r.p.octaves = 1;
    r.arp.noteOn(60, 1.0f);
    r.arp.noteOn(64, 1.0f);
    r.arp.noteOn(67, 1.0f);
    r.run(6000 * 8, 480);
    const auto n = r.onNotes();
    const std::vector<int> expect { 60, 64, 67, 64, 60, 64 };
    REQUIRE(n.size() >= expect.size());
    for (size_t i = 0; i < expect.size(); ++i)
        CHECK(n[i] == expect[i]);
}

TEST_CASE("arp random is seeded and stays inside the pattern", "[arp]")
{
    auto sequence = []
    {
        ArpRun r;
        r.p.mode = ArpMode::Random;
        r.p.octaves = 2;
        r.arp.noteOn(60, 1.0f);
        r.arp.noteOn(64, 1.0f);
        r.arp.noteOn(67, 1.0f);
        r.run(6000 * 40, 480);
        return r.onNotes();
    };
    const auto a = sequence();
    const auto b = sequence();
    REQUIRE(a.size() >= 30);
    CHECK(a == b);
    const std::vector<int> allowed { 60, 64, 67, 72, 76, 79 };
    for (int note : a)
        CHECK(std::find(allowed.begin(), allowed.end(), note) != allowed.end());
    CHECK(std::adjacent_find(a.begin(), a.end()) == a.end()); // no immediate repeats with > 1 note
}

TEST_CASE("arp sync locks to ppq", "[arp]")
{
    const int block = GENERATE(1, 77, 480, 1000);
    ArpRun r;
    r.host = { true, 120.0, 0.0 };
    r.arp.noteOn(60, 1.0f);
    r.run(6000 * 4 + 100, block);
    const auto ons = r.onTimes();
    REQUIRE(ons.size() == 5);
    for (size_t i = 0; i < ons.size(); ++i)
        CHECK(std::abs(ons[i] - 6000.0 * static_cast<double>(i)) <= 1.0);
}

TEST_CASE("arp sync joins the grid mid-step", "[arp]")
{
    ArpRun r;
    r.host = { true, 120.0, 0.1 }; // 0.1 beat in; the next 1/16 line is 0.15 beat = 3600 samples away
    r.arp.noteOn(60, 1.0f);
    r.run(6000 * 2, 480);
    const auto ons = r.onTimes();
    REQUIRE(ons.size() >= 2);
    CHECK(std::abs(ons[0] - 3600.0) <= 1.0);
    CHECK(std::abs(ons[1] - 9600.0) <= 1.0);
}

TEST_CASE("arp resyncs after a transport jump", "[arp]")
{
    ArpRun r;
    r.host = { true, 120.0, 4.0 };
    r.arp.noteOn(60, 1.0f);
    r.run(6000 * 2, 480);
    r.host.ppqPosition = 0.0; // loop back
    r.events.clear();
    const double start = r.pos;
    r.run(6000 * 2, 480);
    const auto ons = r.onTimes();
    REQUIRE(ons.size() >= 2);
    CHECK(std::abs(ons[0] - start) <= 1.0);
    CHECK(std::abs(ons[1] - start - 6000.0) <= 1.0);
}

TEST_CASE("arp free-runs from the first key at tempo", "[arp]")
{
    ArpRun r; // host stopped, bpm 120 (the engine passes tempo.internal here)
    r.run(1000, 100);
    REQUIRE(r.events.empty()); // nothing held, nothing sounds
    r.arp.noteOn(60, 1.0f);
    r.run(6000 * 3, 333);
    const auto ons = r.onTimes();
    REQUIRE(ons.size() >= 3);
    CHECK(std::abs(ons[0] - 1000.0) <= 1.0); // first key press time
    CHECK(std::abs(ons[1] - 7000.0) <= 1.0);
    CHECK(std::abs(ons[2] - 13000.0) <= 1.0);

    SECTION("unsynced uses rateHz")
    {
        ArpRun u;
        u.p.sync = false;
        u.p.rateHz = 8.0f; // 6000 samples at 48 kHz
        u.host = { true, 90.0, 0.0 }; // host tempo is irrelevant
        u.arp.noteOn(60, 1.0f);
        u.run(6000 * 3, 480);
        const auto uo = u.onTimes();
        REQUIRE(uo.size() >= 3);
        CHECK(std::abs(uo[1] - uo[0] - 6000.0) <= 1.0);
        CHECK(std::abs(uo[2] - uo[1] - 6000.0) <= 1.0);
    }
}

TEST_CASE("arp gate length", "[arp]")
{
    const float gate = GENERATE(0.5f, 0.25f, 1.0f);
    ArpRun r;
    r.p.gate = gate;
    r.arp.noteOn(60, 1.0f);
    r.arp.noteOn(64, 1.0f);
    r.run(6000 * 6, 480);
    int checked = 0;
    for (size_t i = 0; i < r.events.size(); ++i)
    {
        if (!r.events[i].on)
            continue;
        for (size_t j = i + 1; j < r.events.size(); ++j)
            if (!r.events[j].on && r.events[j].note == r.events[i].note)
            {
                CHECK(std::abs(r.events[j].t - r.events[i].t - gate * 6000.0) <= 1.0);
                ++checked;
                break;
            }
    }
    CHECK(checked >= 4);
}

TEST_CASE("arp note-off always precedes the next same-pitch note-on", "[arp]")
{
    const int block = GENERATE(1, 32, 77, 480, 1000);
    const float swing = GENERATE(0.0f, 0.5f, 0.75f);
    const bool hostSync = GENERATE(true, false);
    ArpRun r;
    r.p.gate = 1.0f; // maximum: the off lands right at the next step
    r.p.swing = swing;
    if (hostSync)
        r.host = { true, 120.0, 0.0 };
    else
        r.p.sync = false, r.p.rateHz = 8.0f;
    r.arp.noteOn(60, 1.0f); // single note: every step reuses the same pitch
    r.run(6000 * 60, block);

    int sounding = 0, ons = 0;
    double lastOff = -1e9;
    for (const auto& e : r.events)
    {
        if (e.on)
        {
            CHECK(sounding == 0); // the previous note was released before this one starts
            if (ons > 0)
            {
                CHECK(e.t > lastOff);
                CHECK(e.t - lastOff <= 2.0 + swing * 3000.0); // only a sample of gap (plus the swing delay)
            }
            ++sounding;
            ++ons;
        }
        else
        {
            CHECK(sounding == 1);
            --sounding;
            lastOff = e.t;
        }
    }
    CHECK(ons >= 55);
}

TEST_CASE("arp swing delays every second step", "[arp]")
{
    ArpRun r;
    r.p.swing = 0.5f; // odd steps late by 0.5 * 6000 / 2 = 1500
    r.arp.noteOn(60, 1.0f);
    r.run(6000 * 5, 480);
    const auto ons = r.onTimes();
    REQUIRE(ons.size() >= 4);
    CHECK(std::abs(ons[0] - 0.0) <= 1.0);
    CHECK(std::abs(ons[1] - 7500.0) <= 1.0);
    CHECK(std::abs(ons[2] - 12000.0) <= 1.0);
    CHECK(std::abs(ons[3] - 19500.0) <= 1.0);
}

TEST_CASE("arp velocity follows the most recent note", "[arp]")
{
    ArpRun r;
    r.arp.noteOn(60, 0.3f);
    r.arp.noteOn(64, 0.9f);
    r.run(6000 * 2, 480);
    for (const auto& e : r.events)
        if (e.on)
            CHECK(e.vel == 0.9f);
}

TEST_CASE("arp releases its note when all keys go up", "[arp]")
{
    ArpRun r;
    r.p.gate = 1.0f;
    r.arp.noteOn(60, 1.0f);
    r.arp.noteOn(64, 1.0f);
    r.run(6000 + 1000, 480); // mid-step: a note is sounding
    REQUIRE(r.arp.soundingCount() > 0);
    r.arp.noteOff(60);
    r.arp.noteOff(64);
    r.run(6000 * 4, 480);
    CHECK(r.balance() == 0);
    CHECK(r.arp.soundingCount() == 0);
    CHECK(r.arp.heldNoteCount() == 0);
    const size_t before = r.events.size();
    r.run(6000 * 2, 480);
    CHECK(r.events.size() == before); // silent afterwards
}

TEST_CASE("arp stopAll emits offs for sounding notes", "[arp]")
{
    ArpRun r;
    r.arp.noteOn(60, 1.0f);
    r.run(100, 100);
    REQUIRE(r.arp.soundingCount() == 1);
    std::vector<ArpEvent> out;
    out.reserve(64);
    r.arp.stopAll(out);
    REQUIRE(out.size() == 1);
    CHECK(!out[0].on);
    CHECK(out[0].note == 60);
    CHECK(r.arp.soundingCount() == 0);
    CHECK(r.arp.heldNoteCount() == 0);
}

TEST_CASE("arp latch keeps pattern", "[arp]")
{
    ArpRun r;
    r.p.latch = true;
    r.arp.noteOn(60, 1.0f);
    r.arp.noteOn(64, 1.0f);
    r.run(6000 * 2, 480);
    r.arp.noteOff(60);
    r.arp.noteOff(64);
    r.events.clear();
    r.run(6000 * 4, 480);
    auto n = r.onNotes();
    REQUIRE(n.size() >= 4); // still playing the 60/64 pattern after release
    for (int note : n)
        CHECK((note == 60 || note == 64));

    r.arp.noteOn(67, 1.0f); // all keys were up: starts a new pattern
    r.run(6000, 480);       // let the old tail settle
    r.events.clear();
    r.run(6000 * 4, 480);
    n = r.onNotes();
    REQUIRE(n.size() >= 3);
    for (int note : n)
        CHECK(note == 67);
}

TEST_CASE("arp latch off drops released notes", "[arp]")
{
    ArpRun r;
    r.p.latch = true;
    r.arp.noteOn(60, 1.0f);
    r.run(6000, 480);
    r.arp.noteOff(60);
    r.run(6000, 480);
    REQUIRE(r.arp.heldNoteCount() == 1);
    r.p.latch = false;
    r.run(6000, 480);
    CHECK(r.arp.heldNoteCount() == 0);
    CHECK(r.balance() == 0);
}

TEST_CASE("arp sustain pedal acts as a hold", "[arp]")
{
    ArpRun r;
    r.arp.noteOn(60, 1.0f);
    r.run(6000, 480);
    r.arp.setSustain(true);
    r.arp.noteOff(60);
    r.run(6000 * 2, 480);
    CHECK(r.arp.heldNoteCount() == 1);
    r.arp.setSustain(false);
    r.run(6000 * 2, 480);
    CHECK(r.arp.heldNoteCount() == 0);
    CHECK(r.arp.soundingCount() == 0);
    CHECK(r.balance() == 0);
}

TEST_CASE("arp off flushes and stays silent", "[arp]")
{
    ArpRun r;
    r.p.gate = 1.0f;
    r.arp.noteOn(60, 1.0f);
    r.run(3000, 480);
    r.p.on = false;
    r.run(480, 480);
    CHECK(r.balance() == 0);
    const size_t before = r.events.size();
    r.run(6000 * 2, 480);
    CHECK(r.events.size() == before);
}

TEST_CASE("chord memory transposes", "[arp]")
{
    ChordMemory cm;
    CHECK(!cm.hasChord());
    cm.beginLearn();
    CHECK(cm.isLearning());
    cm.noteOnDuringLearn(67); // order does not matter, intervals are relative to the lowest note
    cm.noteOnDuringLearn(60);
    cm.noteOnDuringLearn(63);
    cm.noteOnDuringLearn(63); // duplicates ignored
    cm.endLearn();
    CHECK(!cm.isLearning());
    REQUIRE(cm.hasChord());
    CHECK(cm.intervals() == std::vector<int> { 0, 3, 7 });

    std::vector<int> out;
    out.reserve(16);
    cm.expand(65, out);
    CHECK(out == std::vector<int> { 65, 68, 72 });

    cm.expand(126, out); // clamps to the MIDI range without duplicates
    CHECK(out == std::vector<int> { 126, 127 });

    cm.noteOnDuringLearn(70); // not learning: ignored
    CHECK(cm.intervals() == std::vector<int> { 0, 3, 7 });
}

TEST_CASE("chord memory learn replaces and caps at 8", "[arp]")
{
    ChordMemory cm;
    cm.setIntervals({ 0, 5 });
    CHECK(cm.intervals() == std::vector<int> { 0, 5 });

    cm.beginLearn();
    for (int i = 0; i < 12; ++i)
        cm.noteOnDuringLearn(50 + i);
    cm.endLearn();
    CHECK(cm.intervals().size() == 8);
    CHECK(cm.intervals().front() == 0);

    cm.beginLearn(); // a new learn pass starts from scratch
    cm.noteOnDuringLearn(48);
    cm.noteOnDuringLearn(55);
    cm.endLearn();
    CHECK(cm.intervals() == std::vector<int> { 0, 7 });

    cm.setIntervals({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 });
    CHECK(cm.intervals().size() == 8);
    cm.setIntervals({});
    CHECK(!cm.hasChord());
    std::vector<int> out;
    cm.expand(60, out);
    CHECK(out == std::vector<int> { 60 });
}

TEST_CASE("chord feeds arp", "[arp]")
{
    ChordMemory cm;
    cm.setIntervals({ 0, 4, 7 });
    ArpRun r;
    std::vector<int> expanded;
    expanded.reserve(16);
    cm.expand(60, expanded);
    for (int n : expanded)
        r.arp.noteOn(n, 1.0f);
    r.p.mode = ArpMode::Up;
    r.run(6000 * 5, 480);
    const auto n = r.onNotes();
    const std::vector<int> expect { 60, 64, 67, 60 };
    REQUIRE(n.size() >= expect.size());
    for (size_t i = 0; i < expect.size(); ++i)
        CHECK(n[i] == expect[i]);
}

namespace
{
// Headless processor + snapshot + engine, parameters set through the APVTS like a host would.
struct ERig
{
    test::TestProcessor proc;
    ParamSnapshot snap { proc.apvts };
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    HostTransport transport { false, 120.0, 0.0 };

    explicit ERig(int block = 256)
    {
        engine->prepare(kSr, block);
        set(pid::osc1Wave, static_cast<float>(Waveform::Sine));
        set(pid::mixBalance, 0.0f);
        set(pid::fltCutoff, 20000.0f);
        set(pid::fltEnvAmt, 0.0f);
        set(pid::aenvAttack, 0.001f);
        set(pid::aenvSustain, 1.0f);
        set(pid::aenvRelease, 0.02f);
    }

    void set(const juce::String& id, float value)
    {
        auto* p = proc.apvts.getParameter(id);
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(value));
    }

    using Ev = std::pair<int, juce::MidiMessage>; // sample position relative to the start of this render

    // Renders `samples` in blocks of `block`; events are placed at their sample positions.
    std::vector<float> render(int samples, int block, const std::vector<Ev>& evs = {})
    {
        std::vector<float> out;
        juce::AudioBuffer<float> buf(2, block);
        for (int pos = 0; pos < samples; pos += block)
        {
            const int n = std::min(block, samples - pos);
            buf.setSize(2, n, false, false, true);
            juce::MidiBuffer midi;
            for (const auto& [at, m] : evs)
                if (at >= pos && at < pos + n)
                    midi.addEvent(m, at - pos);
            snap.read(proc.apvts);
            engine->process(buf, midi, snap, transport);
            for (int i = 0; i < n; ++i)
                out.push_back(buf.getSample(0, i));
        }
        return out;
    }

    int soundingNote() const
    {
        int found = -1;
        for (int n = 0; n < 128; ++n)
            if (engine->voices().hasNote(n))
                found = n;
        return found;
    }
};

double rmsOf(const std::vector<float>& x, size_t from, size_t to)
{
    to = std::min(to, x.size());
    double s = 0.0;
    for (size_t i = from; i < to; ++i)
        s += static_cast<double>(x[i]) * x[i];
    return to > from ? std::sqrt(s / static_cast<double>(to - from)) : 0.0;
}
} // namespace

TEST_CASE("engine arp sounds and leaves no stuck voices", "[arp]")
{
    const int block = GENERATE(64, 77, 512);
    ERig r(block);
    r.set(pid::arpOn, 1.0f);
    r.set(pid::arpSync, 0.0f);
    r.set(pid::arpRate, 10.0f);
    r.set(pid::arpGate, 0.5f);

    const int on = 100, off = static_cast<int>(kSr);
    auto out = r.render(static_cast<int>(kSr) * 2, block,
                        { { on, juce::MidiMessage::noteOn(1, 60, 1.0f) },
                          { on, juce::MidiMessage::noteOn(1, 64, 1.0f) },
                          { off, juce::MidiMessage::noteOff(1, 60) },
                          { off, juce::MidiMessage::noteOff(1, 64) } });

    // Silent before the key press, audible while held, silent (all voices released) afterwards.
    CHECK(rmsOf(out, 0, 90) < 1e-6);
    CHECK(rmsOf(out, 4000, 40000) > 0.01);
    CHECK(rmsOf(out, static_cast<size_t>(off) + 4800, out.size()) < 1e-4);
    CHECK(r.engine->voices().activeVoiceCount() == 0);
    CHECK(r.engine->voices().soundingNoteCount() == 0);
}

TEST_CASE("engine arp gates notes", "[arp]")
{
    ERig r(256);
    r.set(pid::arpOn, 1.0f);
    r.set(pid::arpSync, 0.0f);
    r.set(pid::arpRate, 4.0f);  // 12000-sample steps
    r.set(pid::arpGate, 0.25f); // 3000 samples sounding
    auto out = r.render(24000, 256, { { 0, juce::MidiMessage::noteOn(1, 69, 1.0f) } });
    CHECK(rmsOf(out, 500, 2500) > 0.02);   // gate open
    CHECK(rmsOf(out, 6000, 11500) < 1e-3); // gate closed, release done
    CHECK(rmsOf(out, 12500, 14500) > 0.02); // next step
}

TEST_CASE("engine chord expands without arp and releases exactly its notes", "[arp]")
{
    ERig r(256);
    r.engine->chordMemory().setIntervals({ 0, 4, 7 });
    r.set(pid::chordOn, 1.0f);
    r.render(2000, 256, { { 0, juce::MidiMessage::noteOn(1, 60, 1.0f) } });
    CHECK(r.engine->voices().soundingNoteCount() == 3);
    CHECK(r.engine->voices().hasNote(60));
    CHECK(r.engine->voices().hasNote(64));
    CHECK(r.engine->voices().hasNote(67));

    // A second key sharing a chord note (64) must not release it when the first key goes up.
    r.render(2000, 256, { { 0, juce::MidiMessage::noteOn(1, 64, 1.0f) } });
    r.render(8000, 256, { { 0, juce::MidiMessage::noteOff(1, 60) } });
    CHECK(r.engine->voices().hasNote(64));
    CHECK(r.engine->voices().hasNote(68));
    CHECK(!r.engine->voices().hasNote(60));

    r.render(8000, 256, { { 0, juce::MidiMessage::noteOff(1, 64) } });
    CHECK(r.engine->voices().activeVoiceCount() == 0);
}

TEST_CASE("engine chord feeds arp", "[arp]")
{
    ERig r(100);
    r.engine->chordMemory().setIntervals({ 0, 4, 7 });
    r.set(pid::chordOn, 1.0f);
    r.set(pid::arpOn, 1.0f);
    r.set(pid::arpSync, 0.0f);
    r.set(pid::arpRate, 8.0f); // 6000-sample steps
    r.set(pid::arpGate, 0.5f);

    // Poll the voice manager every 100 samples and record each distinct new sounding note.
    std::vector<int> seen;
    for (int i = 0; i < 220; ++i)
    {
        std::vector<ERig::Ev> evs;
        if (i == 0)
            evs.push_back({ 0, juce::MidiMessage::noteOn(1, 60, 1.0f) });
        r.render(100, 100, evs);
        const int n = r.soundingNote();
        if (n >= 0 && (seen.empty() || seen.back() != n))
            seen.push_back(n);
        else if (n < 0 && !seen.empty() && seen.back() != -1)
            seen.push_back(-1); // gap between steps
    }
    seen.erase(std::remove(seen.begin(), seen.end(), -1), seen.end());
    REQUIRE(seen.size() >= 4);
    CHECK(seen[0] == 60);
    CHECK(seen[1] == 64);
    CHECK(seen[2] == 67);
    CHECK(seen[3] == 60);
}

TEST_CASE("engine arp toggled mid-hold never strands a note", "[arp]")
{
    ERig r(256);
    r.set(pid::arpOn, 1.0f);
    r.set(pid::arpSync, 0.0f);
    r.set(pid::arpRate, 10.0f);
    r.set(pid::arpGate, 0.5f);
    r.render(4000, 256, { { 0, juce::MidiMessage::noteOn(1, 60, 1.0f) } });
    r.set(pid::arpOn, 0.0f);
    auto out = r.render(48000, 256);
    CHECK(rmsOf(out, 4800, 48000) > 0.05); // key still held: sustained note, no gating
    CHECK(r.engine->voices().hasNote(60));

    r.render(8000, 256, { { 0, juce::MidiMessage::noteOff(1, 60) } });
    CHECK(r.engine->voices().activeVoiceCount() == 0);

    // And back on while a key is held: the direct note is released and the arp takes over.
    r.render(2000, 256, { { 0, juce::MidiMessage::noteOn(1, 64, 1.0f) } });
    r.set(pid::arpOn, 1.0f);
    r.render(48000, 256);
    r.render(8000, 256, { { 0, juce::MidiMessage::noteOff(1, 64) } });
    CHECK(r.engine->voices().activeVoiceCount() == 0);
}

TEST_CASE("engine arp latch survives key release and all-notes-off clears it", "[arp]")
{
    ERig r(256);
    r.set(pid::arpOn, 1.0f);
    r.set(pid::arpLatch, 1.0f);
    r.set(pid::arpSync, 0.0f);
    r.set(pid::arpRate, 10.0f);
    r.render(4000, 256, { { 0, juce::MidiMessage::noteOn(1, 60, 1.0f) } });
    r.render(256, 256, { { 0, juce::MidiMessage::noteOff(1, 60) } });
    auto out = r.render(24000, 256);
    CHECK(rmsOf(out, 4800, 24000) > 0.01); // still arpeggiating after release
    r.render(8000, 256, { { 0, juce::MidiMessage::allNotesOff(1) } });
    CHECK(r.engine->voices().activeVoiceCount() == 0);
    auto after = r.render(24000, 256);
    CHECK(rmsOf(after, 0, after.size()) < 1e-4); // pattern is gone, nothing restarts
}

TEST_CASE("engine arp sustain pedal does not leave stuck voices", "[arp]")
{
    ERig r(256);
    r.set(pid::arpOn, 1.0f);
    r.set(pid::arpSync, 0.0f);
    r.set(pid::arpRate, 10.0f);
    r.render(256, 256, { { 0, juce::MidiMessage::controllerEvent(1, 64, 127) } });
    r.render(4000, 256,
             { { 0, juce::MidiMessage::noteOn(1, 60, 1.0f) }, { 0, juce::MidiMessage::noteOn(1, 67, 1.0f) } });
    r.render(256, 256, { { 0, juce::MidiMessage::noteOff(1, 60) }, { 0, juce::MidiMessage::noteOff(1, 67) } });
    auto out = r.render(12000, 256);
    CHECK(rmsOf(out, 4800, 12000) > 0.01); // the pedal holds the arp pattern
    r.render(9600, 256, { { 0, juce::MidiMessage::controllerEvent(1, 64, 0) } });
    CHECK(r.engine->voices().activeVoiceCount() == 0);
}

TEST_CASE("engine arp locks to the host transport", "[arp]")
{
    ERig r(480);
    r.transport = { true, 120.0, 0.0 };
    r.set(pid::arpOn, 1.0f);
    r.set(pid::arpSync, 1.0f);
    r.set(pid::arpDiv, static_cast<float>(Division::Div1_16));
    r.set(pid::arpGate, 0.25f);
    juce::AudioBuffer<float> buf(2, 480);
    std::vector<float> out;
    for (int b = 0; b < 100; ++b) // 48000 samples, host play head advancing
    {
        juce::MidiBuffer midi;
        if (b == 0)
            midi.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 0);
        r.snap.read(r.proc.apvts);
        r.engine->process(buf, midi, r.snap, r.transport);
        for (int i = 0; i < 480; ++i)
            out.push_back(buf.getSample(0, i));
        r.transport.ppqPosition += 480 * 120.0 / 60.0 / kSr;
    }
    // Steps every 6000 samples starting at 0: sound at the start of each step, silence at its end.
    for (int k = 0; k < 7; ++k)
    {
        const size_t s = static_cast<size_t>(k) * 6000;
        CHECK(rmsOf(out, s + 200, s + 1300) > 0.02);
        CHECK(rmsOf(out, s + 4000, s + 5900) < 1e-3);
    }
}

// Final review I3: a host that provides a tempo sets the arp rate even while it is stopped (jamming in
// a 90 BPM project must not run at the 120 BPM internal tempo); tempo.internal applies only when there
// is no host tempo (bpm 0, e.g. the standalone app).
TEST_CASE("engine arp follows the host tempo while the host is stopped", "[arp]")
{
    auto run = [](double hostBpm)
    {
        ERig r(480);
        r.transport = { false, hostBpm, 0.0 };
        r.set(pid::tempoInternal, 120.0f);
        r.set(pid::arpOn, 1.0f);
        r.set(pid::arpSync, 1.0f);
        r.set(pid::arpDiv, static_cast<float>(Division::Div1_16));
        r.set(pid::arpGate, 0.25f);
        return r.render(48000, 480, { { 0, juce::MidiMessage::noteOn(1, 69, 1.0f) } });
    };
    SECTION("host stopped at 90 BPM: 1/16 = 8000 samples")
    {
        const auto out = run(90.0);
        for (int k = 0; k < 5; ++k)
        {
            const size_t s = static_cast<size_t>(k) * 8000;
            CHECK(rmsOf(out, s + 200, s + 1300) > 0.02);
            CHECK(rmsOf(out, s + 3500, s + 7900) < 1e-3);
        }
    }
    SECTION("no host tempo: tempo.internal 120 BPM, 1/16 = 6000 samples")
    {
        const auto out = run(0.0);
        for (int k = 0; k < 7; ++k)
        {
            const size_t s = static_cast<size_t>(k) * 6000;
            CHECK(rmsOf(out, s + 200, s + 1300) > 0.02);
            CHECK(rmsOf(out, s + 3500, s + 5900) < 1e-3); // after the release and the chorus delay
        }
    }
}

TEST_CASE("engine chord learn captures played notes and they still sound", "[arp]")
{
    ERig r(256);
    r.engine->chordMemory().beginLearn();
    r.render(2000, 256,
             { { 0, juce::MidiMessage::noteOn(1, 60, 1.0f) },
               { 0, juce::MidiMessage::noteOn(1, 63, 1.0f) },
               { 0, juce::MidiMessage::noteOn(1, 67, 1.0f) } });
    r.engine->chordMemory().endLearn();
    CHECK(r.engine->voices().soundingNoteCount() == 3);
    CHECK(r.engine->chordMemory().intervals() == std::vector<int> { 0, 3, 7 });
}
