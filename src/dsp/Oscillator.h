#pragma once

#include "dsp/Choices.h"
#include "dsp/WaveBank.h"
#include "dsp/WaveTable.h"

namespace racso
{
// Band-limited wavetable oscillator. phaseInc is always cycles per sample.
//
// Table lifetime: setWave() and refreshTables() resolve the table pointers (including the
// custom set) from the WaveBank. The engine calls refreshTables() once per sub-block; the
// bank keeps the previous custom set alive for one extra publish, so pointers resolved at
// block start stay valid for the whole block. The oscillator must not outlive its bank.
class Oscillator
{
public:
    void reset(double phase01 = 0.0) noexcept;

    // Selects the base waveform and remembers the bank. Resolves the tables immediately.
    void setWave(Waveform w, const WaveBank& bank) noexcept;

    // Re-resolves the table pointers from the bank passed to setWave() (picks up a newly
    // published custom set). Cheap; call once per sub-block. No-op before setWave().
    void refreshTables() noexcept;

    // 0 = the selected wave, 1 = the next custom slot (Custom8 -> Custom1; basic waves and
    // pulse morph towards Custom1). Linear crossfade of the two band-limited reads.
    void setShape(float morph01) noexcept;

    // Pulse width as the fraction of the cycle that is positive; clamped to [0.01, 0.99].
    void setPulseWidth(float pw) noexcept;

    // Output at the current phase, then advances the phase by phaseInc.
    float process(double phaseInc) noexcept;

    // True if the last process() call wrapped the phase (the master's sync trigger).
    bool wrapped() const noexcept { return wrapped_; }

    // Time since that wrap in samples, in [0, 1): phase after the wrap divided by phaseInc.
    // Meaningful only while wrapped() is true.
    double fracSinceWrap() const noexcept { return fracSinceWrap_; }

    // Restarts the phase as though the cycle began fracSinceWrap samples ago, i.e. the phase
    // becomes fracSinceWrap * phaseInc. Call after the master's process() and before this
    // oscillator's process() for the same sample. The jump is softened by a 4-sample linear
    // crossfade from the old trajectory to the new one (not band-limited sync).
    void hardSync(double fracSinceWrap, double phaseInc) noexcept;

private:
    static constexpr int kSyncFade = 4;

    float readWave(double phase, const MipBlend& blend) const noexcept;
    float readBoth(double phase, const MipBlend& blend) const noexcept;

    const WaveBank* bank_ = nullptr;
    Waveform wave_ = Waveform::Saw;
    const WaveTable* table_ = nullptr;     // base wave (saw table for Pulse)
    const WaveTable* nextTable_ = nullptr; // morph target

    double phase_ = 0.0;
    double oldPhase_ = 0.0; // trajectory being faded out after a hard sync
    int fadeLeft_ = 0;

    float shape_ = 0.f;
    float pw_ = 0.5f;

    double cachedInc_ = -1.0;
    MipBlend cachedBlend_{};

    bool wrapped_ = false;
    double fracSinceWrap_ = 0.0;
};
} // namespace racso
