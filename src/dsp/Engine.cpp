#include "dsp/Engine.h"

#include <algorithm>
#include <cmath>

#include "dsp/Tempo.h"
#include "dsp/VoiceManager.h"
#include "dsp/WaveBank.h"

namespace racso
{
namespace
{
constexpr double kSmoothSeconds = 0.02;

template <typename SV>
void target(SV& sv, float v, bool snap) noexcept
{
    if (snap)
        sv.setCurrentAndTargetValue(v);
    else
        sv.setTargetValue(v);
}

float syncedHz(double bpm, Division d) noexcept
{
    return static_cast<float>(bpm / 60.0 / divisionBeats(d));
}

inline int srcIndex(ModSrc s) noexcept { return static_cast<int>(s); }
} // namespace

Engine::Engine()
    : bank_(std::make_unique<WaveBank>()), vm_(std::make_unique<VoiceManager>())
{
    arpOut_.reserve(64);
    chordTmp_.reserve(32);
}

Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlock)
{
    // Any block size works: rendering runs in <= kSubBlock pieces (maxBlock is only forwarded).
    sampleRate_ = sampleRate;
    vm_->prepare(sampleRate, bank_.get());
    for (int i = 0; i < 2; ++i)
    {
        globalLfo_[i].prepare(sampleRate);
        globalLfo_[i].reset(0x51ED2700u + static_cast<uint32_t>(i));
        globalLfoVal_[i] = 0.0f;
    }
    limiter_.prepare(sampleRate);
    chorus_.prepare(sampleRate, maxBlock);
    delay_.prepare(sampleRate, maxBlock);
    reverb_.prepare(sampleRate, maxBlock);
    duckEnv_.prepare(sampleRate);
    for (auto& b : dcBlock_)
        b.prepare(sampleRate, 5.0);
    resetSmoothers();
    controllerRate_ = 1.0 / (kControllerSmoothSeconds * sampleRate);
    wheelSmooth_ = wheel_;
    aftertouchSmooth_ = aftertouch_;
    expressionSmooth_ = expression_;
    bendSmooth_ = bend_;
    arp_.prepare(sampleRate);
    arp_.reset();
    arpActive_ = false;
    arpClock_ = arpBlockClock_ = 0;
    pedalDown_ = false;
    clearKeys();
    globalMod_ = {};
    patchFadeRequest_.store(false, std::memory_order_relaxed); // no voices yet: nothing to fade
    patchFadeHold_ = 0;
    firstBlock_ = true;
    prepared_ = true;
}

void Engine::flushAfterBypass() noexcept
{
    if (!prepared_)
        return;
    vm_->allSoundOff();
    arp_.allNotesOff();
    clearKeys();
    pedalDown_ = false;
    if (arpActive_)
        arp_.setSustain(false);
    else
        vm_->sustain(false);
    // FX tails and filter / envelope state from before the bypass must not resume.
    chorus_.reset();
    delay_.reset();
    reverb_.reset();
    for (auto& b : dcBlock_)
        b.reset();
    duckEnv_.reset();
    limiter_.reset();
}

void Engine::resetSmoothers() noexcept
{
    auto r = [this](auto& sv) { sv.reset(sampleRate_, kSmoothSeconds); };
    for (int i = 0; i < 2; ++i)
    {
        r(sm_.shape[i]);
        r(sm_.pw[i]);
        r(sm_.lfoToPitch[i]);
    }
    r(sm_.fine);
    r(sm_.balance);
    r(sm_.ring);
    r(sm_.noise);
    r(sm_.res);
    r(sm_.sep);
    r(sm_.drive);
    r(sm_.keytrack);
    r(sm_.envAmt);
    r(sm_.lfoAmt);
    r(sm_.fenvToPitch);
    r(sm_.cutoff);
    for (auto& s : sm_.slotAmt)
        r(s);
    for (auto& s : sm_.macroAmt)
        r(s);
    for (auto& s : sm_.macroValue)
        r(s);
    r(outGain_);
}

void Engine::setSmootherTargets(const ParamSnapshot& s, bool snap) noexcept
{
    const VoiceParams& p = s.vp;
    for (int i = 0; i < 2; ++i)
    {
        target(sm_.shape[i], p.shape[i], snap);
        target(sm_.pw[i], p.pw[i], snap);
        target(sm_.lfoToPitch[i], p.lfoToPitch[i], snap);
    }
    target(sm_.fine, p.osc2FineCents, snap);
    target(sm_.balance, p.balance, snap);
    target(sm_.ring, p.ring, snap);
    target(sm_.noise, p.noise, snap);
    target(sm_.res, p.res, snap);
    target(sm_.sep, p.sepOct, snap);
    target(sm_.drive, p.driveDb, snap);
    target(sm_.keytrack, p.keytrack, snap);
    target(sm_.envAmt, p.envAmt, snap);
    target(sm_.lfoAmt, p.lfoAmt, snap);
    target(sm_.fenvToPitch, p.fenvToPitch, snap);
    target(sm_.cutoff, std::max(p.cutoffHz, 1.0f), snap);
    for (size_t i = 0; i < 8; ++i)
        target(sm_.slotAmt[i], s.slots[i].amt, snap);
    for (size_t i = 0; i < 16; ++i)
        target(sm_.macroAmt[i], s.macros[i].amt, snap);
    for (size_t i = 0; i < 4; ++i)
        target(sm_.macroValue[i], s.macroValues[i], snap);
    target(outGain_, s.outGainLinear, snap);
}

void Engine::process(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, const ParamSnapshot& s,
                     const HostTransport& transport)
{
    juce::ScopedNoDenormals noDenormals;
    const WaveBank::AudioBlockScope bankBlock(*bank_); // custom-set pointers are only taken in here
    buffer.clear();
    const int n = buffer.getNumSamples();
    const int nch = buffer.getNumChannels();
    if (!prepared_ || n <= 0 || nch <= 0)
        return;

    float* L = buffer.getWritePointer(0);
    float* R = nch > 1 ? buffer.getWritePointer(1) : nullptr;

    if (patchFadeRequest_.exchange(false, std::memory_order_seq_cst))
    {
        vm_->allSoundOff();
        arp_.allNotesOff();
        clearKeys();
        patchFadeHold_ = static_cast<int>(std::ceil(kPatchFadeSeconds * sampleRate_));
    }
    // A staged custom wave set (patch load) goes live only once the fade is over, so no sounding
    // voice jumps to a different table. The fade flag is the veto: the patch requests its fade
    // before staging, and commitPending checks it after loading the staged set.
    if (patchFadeHold_ == 0)
        bank_->commitPending(&patchFadeRequest_);

    // Block-rate state: choice / int / bool parameters apply immediately.
    vm_->configure(s.voice);
    masterOctave_ = s.masterOctave;
    for (int i = 0; i < 2; ++i)
    {
        lfoRetrig_[i] = s.vp.lfo[i].retrig;
        lfoPoly_[i] = s.vp.lfo[i].poly;
    }
    setSmootherTargets(s, firstBlock_);
    firstBlock_ = false;

    vp_ = s.vp; // smoothed fields are overwritten per sub-block
    // Any tempo the host reports wins, also while it is stopped (jamming in a 90 BPM project must
    // not run at tempo.internal); tempo.internal is the fallback when there is none (standalone).
    const double bpm = transport.bpm > 0.0 ? transport.bpm : static_cast<double>(s.tempoInternal);
    for (int i = 0; i < 2; ++i)
        vp_.lfo[i].hz = s.lfoSync[i] ? syncedHz(bpm, s.lfoDiv[i]) : s.lfoRateHz[i];
    vp_.fenv.repeatHz = s.fenvRepeatSync ? syncedHz(bpm, s.fenvRepeatDiv) : s.fenvRepeatRateHz;
    delayRes_ = s.fx.delay;
    if (delayRes_.sync)
    {
        const double beat = 60.0 / std::max(bpm, 1.0);
        delayRes_.timeL = static_cast<float>(beat * divisionBeats(delayRes_.divL));
        delayRes_.timeR = static_cast<float>(beat * divisionBeats(delayRes_.divR));
        delayRes_.sync = false;
    }
    slots_ = s.slots;
    macros_ = s.macros;

    chordOn_ = s.chordOn;
    arpHost_ = { transport.playing && transport.bpm > 0.0, bpm, transport.ppqPosition };
    arpBlockClock_ = arpClock_;
    if (s.arp.on != arpActive_)
        setArpActive(s.arp.on);

    // Sample-accurate MIDI: render up to each event, then apply it.
    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = std::clamp(meta.samplePosition, 0, n - 1);
        if (at > pos)
        {
            renderRange(L, R, pos, at, s);
            pos = at;
        }
        handleMidi(meta.data, meta.numBytes);
    }
    renderRange(L, R, pos, n, s);

    if (patchFadeHold_ > 0)
        patchFadeHold_ = std::max(0, patchFadeHold_ - n);
}

void Engine::renderRange(float* L, float* R, int from, int to, const ParamSnapshot& s) noexcept
{
    for (int pos = from; pos < to; pos += kSubBlock)
    {
        const int m = std::min(kSubBlock, to - pos);
        renderSubBlock(L + pos, R != nullptr ? R + pos : nullptr, m, s);
    }
}

void Engine::renderSubBlock(float* outL, float* outR, int n, const ParamSnapshot& s) noexcept
{
    // Smoothed continuous parameters.
    for (int i = 0; i < 2; ++i)
    {
        vp_.shape[i] = sm_.shape[i].skip(n);
        vp_.pw[i] = sm_.pw[i].skip(n);
        vp_.lfoToPitch[i] = sm_.lfoToPitch[i].skip(n);
    }
    vp_.osc2FineCents = sm_.fine.skip(n);
    vp_.balance = sm_.balance.skip(n);
    vp_.ring = sm_.ring.skip(n);
    vp_.noise = sm_.noise.skip(n);
    vp_.res = sm_.res.skip(n);
    vp_.sepOct = sm_.sep.skip(n);
    vp_.driveDb = sm_.drive.skip(n);
    vp_.keytrack = sm_.keytrack.skip(n);
    vp_.envAmt = sm_.envAmt.skip(n);
    vp_.lfoAmt = sm_.lfoAmt.skip(n);
    vp_.fenvToPitch = sm_.fenvToPitch.skip(n);
    vp_.cutoffHz = sm_.cutoff.skip(n);
    for (size_t i = 0; i < 8; ++i)
        slots_[i].amt = sm_.slotAmt[i].skip(n);
    for (size_t i = 0; i < 16; ++i)
        macros_[i].amt = sm_.macroAmt[i].skip(n);
    for (size_t i = 0; i < 4; ++i)
        macroValues_[i] = sm_.macroValue[i].skip(n);

    // 7-bit controllers (and the bend) glide to their latest value over ~5 ms instead of stepping.
    {
        const float a = 1.0f - std::exp(-static_cast<float>(n) * static_cast<float>(controllerRate_));
        auto glide = [a](float& cur, float goal) noexcept
        {
            cur += (goal - cur) * a;
            if (std::abs(goal - cur) < 1.0e-5f)
                cur = goal; // land exactly (also keeps the value out of denormal territory)
        };
        glide(wheelSmooth_, wheel_);
        glide(aftertouchSmooth_, aftertouch_);
        glide(expressionSmooth_, expression_);
        glide(bendSmooth_, bend_);
    }

    vp_.bend = bendSmooth_ >= 0.0f ? bendSmooth_ * static_cast<float>(s.bendUp) : bendSmooth_ * static_cast<float>(s.bendDown);

    matrix_.setSlots(slots_, macros_, macroValues_);

    // Global mod sources (per-voice entries stay 0; the voices fill them in).
    globalSrc_[srcIndex(ModSrc::ModWheel)] = wheelSmooth_;
    globalSrc_[srcIndex(ModSrc::Aftertouch)] = aftertouchSmooth_;
    globalSrc_[srcIndex(ModSrc::Expression)] = expressionSmooth_;
    globalSrc_[srcIndex(ModSrc::PitchBend)] = bendSmooth_;
    for (size_t i = 0; i < 4; ++i)
        globalSrc_[srcIndex(ModSrc::Macro1) + static_cast<int>(i)] = macroValues_[i];
    globalSrc_[srcIndex(ModSrc::Lfo1)] = lfoPoly_[0] ? 0.0f : globalLfoVal_[0];
    globalSrc_[srcIndex(ModSrc::Lfo2)] = lfoPoly_[1] ? 0.0f : globalLfoVal_[1];

    // Global (mono) LFOs, advanced per sample; rate modulated by the global sources only.
    if (!lfoPoly_[0] || !lfoPoly_[1])
    {
        VoiceModOffsets g;
        matrix_.computeVoice(globalSrc_, g);
        for (int i = 0; i < 2; ++i)
        {
            if (lfoPoly_[i])
            {
                globalLfoVal_[i] = 0.0f;
                continue;
            }
            const ModDst d = i == 0 ? ModDst::Lfo1Rate : ModDst::Lfo2Rate;
            const float off = g.v[static_cast<int>(d)];
            const float hz = vp_.lfo[i].hz * (off == 0.0f ? 1.0f : std::exp2(modScale(d) * off));
            float v = globalLfoVal_[i];
            for (int k = 0; k < n; ++k)
                v = globalLfo_[i].process(hz, vp_.lfo[i].wave, vp_.lfo[i].fade);
            globalLfoVal_[i] = v;
        }
        globalSrc_[srcIndex(ModSrc::Lfo1)] = lfoPoly_[0] ? 0.0f : globalLfoVal_[0];
        globalSrc_[srcIndex(ModSrc::Lfo2)] = lfoPoly_[1] ? 0.0f : globalLfoVal_[1];
    }
    else
        globalLfoVal_[0] = globalLfoVal_[1] = 0.0f;

    matrix_.computeGlobal(globalSrc_, globalMod_);

    vp_.matrix = &matrix_;
    std::copy(std::begin(globalSrc_), std::end(globalSrc_), vp_.globalSrc);

    // Arpeggiator: events land at their sample offsets inside this sub-block.
    if (arpActive_)
    {
        HostTransport h = arpHost_;
        h.ppqPosition += static_cast<double>(arpClock_ - arpBlockClock_) * (h.bpm / 60.0 / sampleRate_);
        arp_.process(n, s.arp, h, static_cast<double>(arpClock_), arpOut_);
    }
    else
        arpOut_.clear();
    arpClock_ += n;

    // Voices (the manager adds into the buffers).
    float l[kSubBlock] = {}, r[kSubBlock] = {};
    int done = 0;
    for (const ArpEvent& e : arpOut_)
    {
        const int at = std::clamp(e.offset, done, n);
        if (at > done)
        {
            vm_->render(l + done, r + done, at - done, vp_, globalLfoVal_);
            done = at;
        }
        applyArpEvent(e);
    }
    if (done < n)
        vm_->render(l + done, r + done, n - done, vp_, globalLfoVal_);

    // DC blocker on the voice sum, then the effects; the ducker follows the (DC-free) dry voice sum.
    dcBlock_[0].process(l, n);
    dcBlock_[1].process(r, n);
    const float duck = duckEnv_.process(l, r, n);
    chorus_.process(l, r, n, s.fx.chorus, globalMod_.chorusMix);
    delay_.process(l, r, n, delayRes_, globalMod_.delayMix, duck);
    reverb_.process(l, r, n, s.fx.reverb, globalMod_.reverbMix);

    // Output stage: master volume (per-sample smoothed), then the safety limiter.
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float g = outGain_.getNextValue();
        l[i] *= g;
        r[i] *= g;
        peak = std::max(peak, std::max(std::abs(l[i]), std::abs(r[i])));
    }
    if (peak > preLimiterPeak_.load(std::memory_order_relaxed))
        preLimiterPeak_.store(peak, std::memory_order_relaxed);
    limiter_.process(l, r, n);

    if (outR != nullptr)
    {
        std::copy(l, l + n, outL);
        std::copy(r, r + n, outR);
    }
    else
    {
        for (int i = 0; i < n; ++i)
            outL[i] = 0.5f * (l[i] + r[i]);
    }
}

void Engine::handleMidi(const uint8_t* data, int size) noexcept
{
    if (data == nullptr || size < 1)
        return;
    const uint8_t status = data[0] & 0xF0;
    const int d1 = size > 1 ? (data[1] & 0x7F) : 0;
    const int d2 = size > 2 ? (data[2] & 0x7F) : 0;

    switch (status)
    {
        case 0x90:
            if (size < 3)
                break;
            if (d2 == 0)
                releaseKey(d1);
            else
                pressKey(d1, static_cast<float>(d2) / 127.0f);
            break;

        case 0x80:
            if (size >= 2)
                releaseKey(d1);
            break;

        case 0xB0:
            if (size < 3)
                break;
            switch (d1)
            {
                case 1: wheel_ = static_cast<float>(d2) / 127.0f; break;
                case 11: expression_ = static_cast<float>(d2) / 127.0f; break;
                case 64: setPedal(d2 >= 64); break;
                case 120:
                    vm_->allSoundOff();
                    arp_.allNotesOff();
                    clearKeys();
                    break;
                case 121: // reset all controllers
                    wheel_ = aftertouch_ = expression_ = bend_ = 0.0f;
                    setPedal(false);
                    break;
                case 123:
                    vm_->allNotesOff();
                    arp_.allNotesOff();
                    clearKeys();
                    break;
                default: break;
            }
            break;

        case 0xD0:
            if (size >= 2)
                aftertouch_ = static_cast<float>(d1) / 127.0f;
            break;

        case 0xE0:
            if (size >= 3)
            {
                const int v = ((d2 << 7) | d1) - 8192;
                bend_ = v >= 0 ? static_cast<float>(v) / 8191.0f : static_cast<float>(v) / 8192.0f;
            }
            break;

        default: break;
    }
}

void Engine::routeOn(int note, float vel) noexcept
{
    if (arpActive_)
        arp_.noteOn(note, vel);
    else
        vm_->noteOn(note, vel);
}

void Engine::routeOff(int note) noexcept
{
    if (arpActive_)
        arp_.noteOff(note);
    else
        vm_->noteOff(note);
}

void Engine::refNote(int note, float vel) noexcept
{
    noteVel_[static_cast<size_t>(note)] = vel;
    if (noteRef_[static_cast<size_t>(note)]++ == 0)
        routeOn(note, vel);
}

void Engine::unrefNote(int note) noexcept
{
    uint8_t& r = noteRef_[static_cast<size_t>(note)];
    if (r > 0 && --r == 0)
        routeOff(note);
}

void Engine::pressKey(int key, float vel) noexcept
{
    const int note = std::clamp(key + 12 * masterOctave_, 0, 127);

    chordTmp_.clear();
    if (chord_.isLearning())
    {
        chord_.noteOnDuringLearn(note); // the note still sounds as played
        chordTmp_.push_back(note);
    }
    else if (chordOn_ && chord_.hasChord())
        chord_.expand(note, chordTmp_);
    else
        chordTmp_.push_back(note);
    const int count = std::min(static_cast<int>(chordTmp_.size()), kMaxChord);

    KeyRec& rec = keys_[static_cast<size_t>(key)];
    if (rec.n == 0)
    {
        if (keysDown_ == 0)
            for (int i = 0; i < 2; ++i)
                if (!lfoPoly_[i])
                    globalLfo_[i].noteOn(lfoRetrig_[i]); // first key: restart fade (and phase)
        ++keysDown_;
    }

    auto contains = [](const uint8_t* a, int n, int v)
    {
        for (int i = 0; i < n; ++i)
            if (a[i] == v)
                return true;
        return false;
    };
    uint8_t fresh[kMaxChord];
    for (int i = 0; i < count; ++i)
        fresh[i] = static_cast<uint8_t>(chordTmp_[static_cast<size_t>(i)]);

    // Re-press (e.g. after an octave change): release the notes this key no longer produces.
    const KeyRec old = rec;
    for (int i = 0; i < old.n; ++i)
        if (!contains(fresh, count, old.notes[static_cast<size_t>(i)]))
            unrefNote(old.notes[static_cast<size_t>(i)]);

    for (int i = 0; i < count; ++i)
    {
        if (contains(old.notes.data(), old.n, fresh[i]))
        {
            noteVel_[fresh[i]] = vel; // same note again: retrigger without touching the count
            routeOn(fresh[i], vel);
        }
        else
            refNote(fresh[i], vel);
    }

    rec.n = static_cast<uint8_t>(count);
    for (int i = 0; i < count; ++i)
        rec.notes[static_cast<size_t>(i)] = fresh[i];
}

void Engine::releaseKey(int key) noexcept
{
    KeyRec& rec = keys_[static_cast<size_t>(key)];
    if (rec.n == 0)
        return;
    const KeyRec old = rec;
    rec.n = 0;
    keysDown_ = std::max(0, keysDown_ - 1);
    for (int i = 0; i < old.n; ++i)
        unrefNote(old.notes[static_cast<size_t>(i)]);
}

void Engine::clearKeys() noexcept
{
    for (auto& k : keys_)
        k.n = 0;
    noteRef_.fill(0);
    keysDown_ = 0;
}

void Engine::setPedal(bool down) noexcept
{
    pedalDown_ = down;
    if (arpActive_)
        arp_.setSustain(down); // the pedal holds the arp pattern instead of the voices
    else
        vm_->sustain(down);
}

void Engine::applyArpEvent(const ArpEvent& e) noexcept
{
    if (e.on)
        vm_->noteOn(e.note, e.vel);
    else
        vm_->noteOff(e.note);
}

void Engine::setArpActive(bool on) noexcept
{
    if (on == arpActive_)
        return;
    if (on)
    {
        arpActive_ = true;
        vm_->sustain(false);
        arp_.setSustain(pedalDown_);
        for (int n = 0; n < 128; ++n) // held keys move from the voices to the arp
            if (noteRef_[static_cast<size_t>(n)] > 0)
            {
                vm_->noteOff(n);
                arp_.noteOn(n, noteVel_[static_cast<size_t>(n)]);
            }
    }
    else
    {
        arpOut_.clear();
        arp_.stopAll(arpOut_); // note-offs for whatever the arp is sounding right now
        for (const ArpEvent& e : arpOut_)
            applyArpEvent(e);
        arpOut_.clear();
        arpActive_ = false;
        arp_.setSustain(false);
        vm_->sustain(pedalDown_);
        for (int n = 0; n < 128; ++n) // held keys move from the arp to the voices
            if (noteRef_[static_cast<size_t>(n)] > 0)
                vm_->noteOn(n, noteVel_[static_cast<size_t>(n)]);
    }
}
} // namespace racso
