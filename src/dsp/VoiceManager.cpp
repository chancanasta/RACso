#include "dsp/VoiceManager.h"

#include <algorithm>
#include <limits>

namespace racso
{
namespace
{
uint32_t mix32(uint32_t x) noexcept
{
    x += 0x9E3779B9u;
    x ^= x >> 16;
    x *= 0x21F0AAADu;
    x ^= x >> 15;
    x *= 0x735A2D97u;
    x ^= x >> 15;
    return x;
}

float hashBipolar(uint32_t h) noexcept
{
    return static_cast<float>(static_cast<int32_t>(h)) * (1.0f / 2147483648.0f);
}

constexpr float kSpreadPanRange = 0.7f;
constexpr float kAlternatePan = 0.5f;
} // namespace

void VoiceManager::prepare(double sampleRate, const WaveBank* bank)
{
    for (int i = 0; i < kVoiceStorage; ++i)
    {
        voices_[static_cast<size_t>(i)].prepare(sampleRate, bank);
        voices_[static_cast<size_t>(i)].setLfoSeed(0x1000u + static_cast<uint32_t>(i)); // distinct per voice
        voices_[static_cast<size_t>(i)].setPanOffset(0.0f);
    }
    owned_.fill(false);
    for (Note& n : notes_)
        n = Note{};
    keyDown_.fill(false);
    heldCount_ = 0;
    sustain_ = false;
    ageCounter_ = seedCounter_ = noteCounter_ = 0;
    lastPitchValid_ = false;
    lastKey_ = -1;
    protectLen_ = std::max(1, static_cast<int>(sampleRate * 0.02));
    prepared_ = true;
}

// --- helpers -----------------------------------------------------------------------------------

int VoiceManager::unisonCount() const noexcept
{
    const int poly = cfg_.mode == PlayMode::Poly ? std::clamp(cfg_.polyphony, 1, kVoicePool) : 1;
    return std::max(1, std::min(cfg_.unison, kVoicePool / poly));
}

float VoiceManager::detuneSemis(int k, int nv) const noexcept
{
    if (nv <= 1)
        return 0.0f;
    const float pos = static_cast<float>(k) / static_cast<float>(nv - 1) - 0.5f; // -0.5..0.5
    return pos * cfg_.uniDetuneCents * 0.01f;
}

float VoiceManager::glideSeconds(int k, int nv) const noexcept
{
    const float pos = nv > 1 ? static_cast<float>(k) / static_cast<float>(nv - 1) - 0.5f : 0.0f;
    return std::max(0.0f, cfg_.glideTime * (1.0f + cfg_.glideSpread * pos));
}

bool VoiceManager::glideAllowed(bool previousKeyHeld) const noexcept
{
    switch (cfg_.glideMode)
    {
        case GlideMode::Always: return true;
        case GlideMode::Legato: return previousKeyHeld;
        default: return false;
    }
}

float VoiceManager::basePan(uint32_t seed) noexcept
{
    const uint32_t count = noteCounter_++;
    switch (cfg_.panMode)
    {
        case PanMode::Alternate: return (count & 1u) != 0u ? kAlternatePan : -kAlternatePan;
        case PanMode::Spread: return hashBipolar(mix32(seed ^ 0xB5297A4Du)) * kSpreadPanRange;
        default: return 0.0f;
    }
}

int VoiceManager::countUsedNotes() const noexcept
{
    int c = 0;
    for (const Note& n : notes_)
        c += n.used ? 1 : 0;
    return c;
}

int VoiceManager::findFreeNote() const noexcept
{
    for (int i = 0; i < kVoicePool; ++i)
        if (!notes_[static_cast<size_t>(i)].used)
            return i;
    return -1;
}

bool VoiceManager::noteActive(const Note& n) const noexcept
{
    for (int k = 0; k < n.nv; ++k)
        if (voices_[n.voices[static_cast<size_t>(k)]].active())
            return true;
    return false;
}

float VoiceManager::noteLoudness(const Note& n) const noexcept
{
    float sum = 0.0f;
    for (int k = 0; k < n.nv; ++k)
    {
        const Voice& v = voices_[n.voices[static_cast<size_t>(k)]];
        sum += v.level() * v.velocity(); // velocity as a proxy for the (block-level) velocity->amp amount
    }
    return sum;
}

int VoiceManager::pickVictim() const noexcept
{
    int oldestReleased = -1, quietest = -1, oldest = -1;
    uint32_t oldestRelease = std::numeric_limits<uint32_t>::max(), quietestAge = std::numeric_limits<uint32_t>::max(),
             oldestAge = std::numeric_limits<uint32_t>::max();
    float lowest = std::numeric_limits<float>::max();
    for (int i = 0; i < kVoicePool; ++i)
    {
        const Note& n = notes_[static_cast<size_t>(i)];
        if (!n.used)
            continue;
        if (n.age < oldestAge)
        {
            oldestAge = n.age;
            oldest = i;
        }
        if (n.state == NoteState::Released && n.releasedAt < oldestRelease)
        {
            oldestRelease = n.releasedAt;
            oldestReleased = i;
        }
        if (n.protectSamples > 0)
            continue; // just started: its level is not yet meaningful
        const float loud = noteLoudness(n);
        if (loud < lowest || (loud == lowest && n.age < quietestAge))
        {
            lowest = loud;
            quietestAge = n.age;
            quietest = i;
        }
    }
    if (oldestReleased >= 0)
        return oldestReleased;
    return quietest >= 0 ? quietest : oldest;
}

int VoiceManager::ownedVoiceCount() const noexcept
{
    int c = 0;
    for (const bool o : owned_)
        c += o ? 1 : 0;
    return c;
}

void VoiceManager::stealNote(int idx)
{
    Note& n = notes_[static_cast<size_t>(idx)];
    for (int k = 0; k < n.nv; ++k)
    {
        const size_t vi = n.voices[static_cast<size_t>(k)];
        voices_[vi].steal();
        owned_[vi] = false; // keeps fading (active) until idle, then is free again
    }
    n.used = false;
    n.nv = 0;
}

void VoiceManager::releaseNote(Note& n)
{
    for (int k = 0; k < n.nv; ++k)
        voices_[n.voices[static_cast<size_t>(k)]].release();
    n.state = NoteState::Released;
    n.releasedAt = ++ageCounter_;
}

void VoiceManager::reapNotes()
{
    for (Note& n : notes_)
    {
        if (!n.used || noteActive(n))
            continue;
        for (int k = 0; k < n.nv; ++k)
            owned_[n.voices[static_cast<size_t>(k)]] = false;
        n.used = false;
        n.nv = 0;
    }
}

bool VoiceManager::allocateVoices(Note& n, int count)
{
    n.nv = 0;
    // Hard cap: sounding notes own at most kVoicePool voices, whatever the config history.
    while (ownedVoiceCount() + count > kVoicePool)
    {
        const int victim = pickVictim();
        if (victim < 0)
            break;
        stealNote(victim);
    }
    auto take = [&](bool fadingOnly) {
        while (n.nv < count)
        {
            int best = -1;
            float bestLevel = std::numeric_limits<float>::max();
            for (int i = 0; i < kVoiceStorage; ++i)
            {
                const Voice& v = voices_[static_cast<size_t>(i)];
                if (owned_[static_cast<size_t>(i)])
                    continue;
                if (!fadingOnly)
                {
                    if (!v.active()) // free voice: take it
                    {
                        best = i;
                        break;
                    }
                }
                else if (v.active() && v.level() < bestLevel) // quietest fading voice
                {
                    best = i;
                    bestLevel = v.level();
                }
            }
            if (best < 0)
                return;
            owned_[static_cast<size_t>(best)] = true;
            n.voices[static_cast<size_t>(n.nv++)] = static_cast<uint8_t>(best);
        }
    };

    take(false);
    if (n.nv < count)
        take(true); // all free voices used: re-use voices that are already fading out
    while (n.nv < count) // pathological (config changes while sounding): steal whole notes
    {
        const int victim = pickVictim();
        if (victim < 0)
            break;
        stealNote(victim);
        take(false);
        take(true);
    }
    return n.nv > 0;
}

bool VoiceManager::anyKeyPhysicallyHeld() const noexcept
{
    for (int i = 0; i < heldCount_; ++i)
        if (!held_[static_cast<size_t>(i)].sustained)
            return true;
    return false;
}

void VoiceManager::removeHeld(int key) noexcept
{
    for (int i = 0; i < heldCount_; ++i)
    {
        if (held_[static_cast<size_t>(i)].key == key)
        {
            for (int j = i; j + 1 < heldCount_; ++j)
                held_[static_cast<size_t>(j)] = held_[static_cast<size_t>(j + 1)];
            --heldCount_;
            return;
        }
    }
}

// --- note start / pitch ------------------------------------------------------------------------

void VoiceManager::duoKeys(int& low, int& high) const noexcept
{
    low = 127;
    high = 0;
    for (int i = 0; i < heldCount_; ++i)
    {
        low = std::min(low, held_[static_cast<size_t>(i)].key);
        high = std::max(high, held_[static_cast<size_t>(i)].key);
    }
}

void VoiceManager::triggerVoices(Note& n, int key, float vel, bool glide, bool existing)
{
    const uint32_t seedBase = nextSeed();
    const float pan = basePan(seedBase);
    int low = key, high = key;
    if (cfg_.mode == PlayMode::Duo)
        duoKeys(low, high);

    for (int k = 0; k < n.nv; ++k)
    {
        Voice& v = voices_[n.voices[static_cast<size_t>(k)]];
        const float det = detuneSemis(k, n.nv);
        const float target = static_cast<float>(key) + det;
        const float gs = glide ? glideSeconds(k, n.nv) : 0.0f;

        float startPitch = target;
        if (glide)
        {
            if (existing)
                startPitch = v.currentPitch();
            else if (lastPitchValid_)
                startPitch = lastPitch_ + det;
        }

        const float prevOsc0 = v.oscPitch(0), prevOsc1 = v.oscPitch(1);
        v.start(key, vel, startPitch, seedBase + static_cast<uint32_t>(k));

        const float spreadPos = n.nv > 1 ? 2.0f * static_cast<float>(k) / static_cast<float>(n.nv - 1) - 1.0f : 0.0f;
        v.setPanOffset(std::clamp(pan + spreadPos * cfg_.uniSpread, -1.0f, 1.0f));

        if (cfg_.mode == PlayMode::Duo)
        {
            if (existing)
            {
                // start() drops the oscillator overrides: put them back so they glide from where
                // they were.
                v.setOscPitch(0, prevOsc0);
                v.setOscPitch(1, prevOsc1);
            }
            v.setOscPitch(0, static_cast<float>(low) + det, gs, cfg_.glideType);
            v.setOscPitch(1, static_cast<float>(high) + det, gs, cfg_.glideType);
        }
        else if (startPitch != target)
            v.setTargetPitch(target, gs, cfg_.glideType);
    }
    n.protectSamples = protectLen_;
    lastPitch_ = static_cast<float>(key);
    lastKey_ = key;
    lastPitchValid_ = true;
}

void VoiceManager::applyPitch(Note& n, bool glide)
{
    int low = n.key, high = n.key;
    if (cfg_.mode == PlayMode::Duo)
        duoKeys(low, high);
    for (int k = 0; k < n.nv; ++k)
    {
        Voice& v = voices_[n.voices[static_cast<size_t>(k)]];
        const float det = detuneSemis(k, n.nv);
        const float gs = glide ? glideSeconds(k, n.nv) : 0.0f;
        if (cfg_.mode == PlayMode::Duo)
        {
            v.setOscPitch(0, static_cast<float>(low) + det, gs, cfg_.glideType);
            v.setOscPitch(1, static_cast<float>(high) + det, gs, cfg_.glideType);
        }
        else
            v.setTargetPitch(static_cast<float>(n.key) + det, gs, cfg_.glideType);
    }
    lastPitch_ = static_cast<float>(n.key);
    lastKey_ = n.key;
    lastPitchValid_ = true;
}

// --- poly --------------------------------------------------------------------------------------

void VoiceManager::noteOnPoly(int note, float vel)
{
    const bool prevHeld = lastKey_ >= 0 && keyDown_[static_cast<size_t>(lastKey_)];
    const bool glide = glideAllowed(prevHeld);
    keyDown_[static_cast<size_t>(note)] = true;

    // Same key pressed again while it still sounds as held / pedal-sustained: retrigger its
    // voices instead of stacking a second note that a single note-off could not release.
    for (Note& n : notes_)
    {
        if (n.used && n.key == note && n.state != NoteState::Released)
        {
            n.state = NoteState::Held;
            n.age = ++ageCounter_;
            triggerVoices(n, note, vel, glide, true);
            return;
        }
    }

    const int poly = std::clamp(cfg_.polyphony, 1, kVoicePool);
    while (countUsedNotes() >= poly)
    {
        const int victim = pickVictim();
        if (victim < 0)
            break;
        stealNote(victim);
    }
    const int slot = findFreeNote();
    if (slot < 0)
        return;
    Note& n = notes_[static_cast<size_t>(slot)];
    n.state = NoteState::Held;
    n.key = note;
    n.age = ++ageCounter_;
    if (!allocateVoices(n, unisonCount())) // n.used is still false: it cannot be its own victim
        return;
    n.used = true;
    triggerVoices(n, note, vel, glide, false);
}

void VoiceManager::noteOffPoly(int note)
{
    keyDown_[static_cast<size_t>(note)] = false;
    for (Note& n : notes_)
    {
        if (n.used && n.key == note && n.state == NoteState::Held)
        {
            if (sustain_)
                n.state = NoteState::Sustained;
            else
                releaseNote(n);
            return;
        }
    }
}

// --- mono / duo --------------------------------------------------------------------------------

void VoiceManager::noteOnMonoDuo(int note, float vel)
{
    const bool physHeldBefore = anyKeyPhysicallyHeld();
    const bool glide = glideAllowed(physHeldBefore);
    keyDown_[static_cast<size_t>(note)] = true;

    removeHeld(note);
    if (heldCount_ == kMaxHeldKeys) // full: forget the oldest key
    {
        for (int j = 0; j + 1 < heldCount_; ++j)
            held_[static_cast<size_t>(j)] = held_[static_cast<size_t>(j + 1)];
        --heldCount_;
    }
    held_[static_cast<size_t>(heldCount_++)] = HeldKey{ note, vel, false };

    Note& n = notes_[0];
    const bool slotSounding = n.used && noteActive(n);
    if (n.used && !slotSounding)
    {
        for (int k = 0; k < n.nv; ++k)
            owned_[n.voices[static_cast<size_t>(k)]] = false;
        n.used = false;
        n.nv = 0;
    }

    if (!slotSounding)
    {
        n.state = NoteState::Held;
        n.key = note;
        n.age = ++ageCounter_;
        if (!allocateVoices(n, unisonCount()))
            return;
        n.used = true;
        triggerVoices(n, note, vel, glide, false);
    }
    else if (cfg_.legato && physHeldBefore)
    {
        n.key = note;
        n.state = NoteState::Held;
        applyPitch(n, glide); // pitch only: envelopes keep running
    }
    else
    {
        n.key = note;
        n.state = NoteState::Held;
        triggerVoices(n, note, vel, glide, true);
    }
}

void VoiceManager::noteOffMonoDuo(int note)
{
    keyDown_[static_cast<size_t>(note)] = false;
    for (int i = 0; i < heldCount_; ++i)
    {
        if (held_[static_cast<size_t>(i)].key != note)
            continue;
        if (sustain_)
        {
            held_[static_cast<size_t>(i)].sustained = true;
            return;
        }
        removeHeld(note);
        updateMonoDuoAfterRelease();
        return;
    }
}

void VoiceManager::updateMonoDuoAfterRelease()
{
    Note& n = notes_[0];
    if (!n.used)
        return;
    if (heldCount_ == 0)
    {
        if (n.state != NoteState::Released)
            releaseNote(n);
        return;
    }
    // Keys remain: follow the new top key (mono) / lowest + highest (duo), no retrigger.
    n.key = held_[static_cast<size_t>(heldCount_ - 1)].key;
    n.state = anyKeyPhysicallyHeld() ? NoteState::Held : NoteState::Sustained;
    applyPitch(n, cfg_.glideMode != GlideMode::Off);
}

// --- public API --------------------------------------------------------------------------------

void VoiceManager::configure(const VoiceConfig& in)
{
    VoiceConfig c = in;
    c.polyphony = std::clamp(c.polyphony, 1, kVoicePool);
    c.unison = std::clamp(c.unison, 1, kVoicePool);
    const bool modeChanged = c.mode != cfg_.mode;
    cfg_ = c;
    if (modeChanged)
    {
        allSoundOff();
        return;
    }
    if (cfg_.mode != PlayMode::Poly)
        return;
    while (countUsedNotes() > cfg_.polyphony) // steal the oldest surplus notes
    {
        int oldest = -1;
        uint32_t age = std::numeric_limits<uint32_t>::max();
        for (int i = 0; i < kVoicePool; ++i)
        {
            const Note& n = notes_[static_cast<size_t>(i)];
            if (n.used && n.age < age)
            {
                age = n.age;
                oldest = i;
            }
        }
        if (oldest < 0)
            break;
        stealNote(oldest);
    }
}

void VoiceManager::noteOn(int note, float velocity)
{
    if (note < 0 || note > 127)
        return;
    if (velocity <= 0.0f)
    {
        noteOff(note);
        return;
    }
    reapNotes();
    if (cfg_.mode == PlayMode::Poly)
        noteOnPoly(note, velocity);
    else
        noteOnMonoDuo(note, velocity);
}

void VoiceManager::noteOff(int note)
{
    if (note < 0 || note > 127)
        return;
    if (cfg_.mode == PlayMode::Poly)
        noteOffPoly(note);
    else
        noteOffMonoDuo(note);
}

void VoiceManager::sustain(bool down)
{
    sustain_ = down;
    if (down)
        return;
    if (cfg_.mode == PlayMode::Poly)
    {
        for (Note& n : notes_)
            if (n.used && n.state == NoteState::Sustained)
                releaseNote(n);
        return;
    }
    bool removed = false;
    for (int i = heldCount_ - 1; i >= 0; --i)
    {
        if (held_[static_cast<size_t>(i)].sustained)
        {
            removeHeld(held_[static_cast<size_t>(i)].key);
            removed = true;
        }
    }
    if (removed)
        updateMonoDuoAfterRelease();
}

void VoiceManager::allNotesOff()
{
    for (Note& n : notes_)
        if (n.used)
            releaseNote(n);
    heldCount_ = 0;
    keyDown_.fill(false);
}

void VoiceManager::allSoundOff()
{
    for (int i = 0; i < kVoicePool; ++i)
        if (notes_[static_cast<size_t>(i)].used)
            stealNote(i);
    heldCount_ = 0;
    keyDown_.fill(false);
}

void VoiceManager::render(float* L, float* R, int n, const VoiceParams& p, const float* globalLfo)
{
    for (Voice& v : voices_)
        v.render(L, R, n, p, globalLfo); // idle voices only publish the LFO retrig flags
    for (Note& note : notes_)
        note.protectSamples = std::max(0, note.protectSamples - n);
    reapNotes();
}

int VoiceManager::activeVoiceCount() const
{
    int c = 0;
    for (const Voice& v : voices_)
        c += v.active() ? 1 : 0;
    return c;
}

int VoiceManager::soundingNoteCount() const
{
    int c = 0;
    for (const Note& n : notes_)
        c += (n.used && noteActive(n)) ? 1 : 0;
    return c;
}

bool VoiceManager::hasNote(int key) const
{
    for (const Note& n : notes_)
        if (n.used && n.key == key)
            return true;
    return false;
}
} // namespace racso
