#pragma once

#include "ui/sections/SectionBase.h"

namespace racso
{
// VOICE / GLIDE: play mode, polyphony, unison (voices, detune, width), legato, glide mode / time /
// spread / type.
class VoiceSection final : public SectionBase
{
public:
    explicit VoiceSection(UiContext&);

private:
    void layoutContent() override;
    Switch *mode_ = nullptr, *glideMode_ = nullptr, *glideType_ = nullptr, *legato_ = nullptr;
    Stepper *poly_ = nullptr, *unison_ = nullptr;
    Knob *detune_ = nullptr, *width_ = nullptr, *glideTime_ = nullptr, *glideSpread_ = nullptr;
};
} // namespace racso
