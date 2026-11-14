#pragma once

#include <array>
#include <cstdint>

#include "dsp/Choices.h"
#include "dsp/Voice.h"
#include "dsp/WaveBank.h"

namespace racso
{
constexpr int kVoicePool = 32;

struct VoiceConfig
{
    PlayMode mode = PlayMode::Poly;
    int polyphony = 8;
    bool legato = false; // mono / duo: a new key while another is held does not retrigger envelopes
    int unison = 1;
    float uniDetuneCents = 0.0f; // total spread: voices sit symmetrically over +-uniDetuneCents / 2
    float uniSpread = 0.0f;      // 0..1: voices pan symmetrically over +-uniSpread
    GlideMode glideMode = GlideMode::Off;
    float glideTime = 0.0f; // seconds (Time) or seconds per octave (Rate)
    GlideType glideType = GlideType::Time;
    float glideSpread = 0.0f; // unison voice k glides (1 + glideSpread * (k/(u-1) - 0.5)) times as long
    PanMode panMode = PanMode::Centre;
};

// Allocates voices to played keys. A *note* is one played key (poly) or the single mono / duo
// slot, owning u = max(1, min(unison, kVoicePool / polyphony)) unison voices.
//
// Voices live in a storage of 2 * kVoicePool: a stolen note's voices fade out over 3 ms
// (Voice::steal) while the new note takes other voices, so a steal never cuts a voice off. At
// most kVoicePool voices are owned by sounding notes (enforced at allocation, also when the
// config changes while notes sound: whole notes are stolen in the usual order until the new note
// fits); the rest only host fading voices.
//
// Victim order: the note released longest ago; else the quietest note, ignoring notes younger
// than ~20 ms (their envelope level says nothing yet: a chord arriving in one block must not
// steal itself); if every note is that young, the oldest.
//
// Allocation-free and lock-free: all state is in fixed arrays. render() ADDS into L / R.
class VoiceManager
{
public:
    static constexpr int kVoiceStorage = 2 * kVoicePool;
    static constexpr int kMaxHeldKeys = 16;

    void prepare(double sampleRate, const WaveBank* bank);

    // Safe to call every block. Changing the play mode does allSoundOff(); lowering the
    // polyphony steals the oldest surplus notes; everything else only affects new notes.
    void configure(const VoiceConfig& cfg);

    void noteOn(int note, float velocity); // velocity <= 0 is a note-off
    void noteOff(int note);
    void sustain(bool down);
    void allNotesOff(); // CC123: release everything (also pedal-held notes)
    void allSoundOff(); // CC120: steal everything (3 ms fade)

    void render(float* L, float* R, int n, const VoiceParams& p, const float* globalLfo);

    int activeVoiceCount() const;
    int soundingNoteCount() const;

    // Introspection (tests / UI).
    bool hasNote(int key) const; // a played note for `key` is currently owned (not stolen)
    int ownedVoiceCount() const noexcept; // voices owned by sounding notes (<= kVoicePool)
    const Voice& voice(int index) const noexcept { return voices_[static_cast<size_t>(index)]; }

private:
    enum class NoteState : uint8_t { Held, Sustained, Released };

    struct Note
    {
        bool used = false;
        NoteState state = NoteState::Held;
        int key = -1;
        uint32_t age = 0;        // monotonic note-on order
        int protectSamples = 0;  // > 0: just started, not yet a stealing candidate by loudness
        uint32_t releasedAt = 0; // monotonic release order (valid in state Released)
        int nv = 0;
        std::array<uint8_t, kVoicePool> voices{};
    };

    struct HeldKey
    {
        int key = 0;
        float vel = 1.0f;
        bool sustained = false; // key physically up, kept alive by the pedal
    };

    int unisonCount() const noexcept;
    float detuneSemis(int k, int nv) const noexcept;
    float glideSeconds(int k, int nv) const noexcept;
    bool glideAllowed(bool previousKeyHeld) const noexcept;
    float basePan(uint32_t seed) noexcept;
    uint32_t nextSeed() noexcept { return ++seedCounter_ * 0x40u; }

    int findFreeNote() const noexcept;
    int countUsedNotes() const noexcept;
    bool noteActive(const Note& n) const noexcept;
    float noteLoudness(const Note& n) const noexcept;
    int pickVictim() const noexcept; // oldest released note, else the quietest; -1 if none
    void stealNote(int idx);
    void releaseNote(Note& n);
    void reapNotes(); // frees notes whose voices have all gone idle
    bool allocateVoices(Note& n, int count);
    void duoKeys(int& low, int& high) const noexcept;

    // Starts (or retriggers) the voices of `n`. `existing`: the voices are already sounding
    // (their own pitch is the glide start); otherwise the glide starts at the last played pitch.
    void triggerVoices(Note& n, int key, float vel, bool glide, bool existing);
    void applyPitch(Note& n, bool glide);

    void noteOnPoly(int note, float vel);
    void noteOffPoly(int note);
    void noteOnMonoDuo(int note, float vel);
    void noteOffMonoDuo(int note);
    void updateMonoDuoAfterRelease();
    bool anyKeyPhysicallyHeld() const noexcept;
    void removeHeld(int key) noexcept;

    VoiceConfig cfg_;
    std::array<Voice, kVoiceStorage> voices_;
    std::array<bool, kVoiceStorage> owned_{};
    std::array<Note, kVoicePool> notes_;
    std::array<bool, 128> keyDown_{};

    std::array<HeldKey, kMaxHeldKeys> held_{};
    int heldCount_ = 0;

    bool sustain_ = false;
    uint32_t ageCounter_ = 0, seedCounter_ = 0, noteCounter_ = 0;
    float lastPitch_ = 60.0f;
    int lastKey_ = -1;
    bool lastPitchValid_ = false;
    int protectLen_ = 960; // ~20 ms
    bool prepared_ = false;
};
} // namespace racso
