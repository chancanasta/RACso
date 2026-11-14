#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>

#include "dsp/Tempo.h"

namespace racso
{

namespace
{
juce::File settingsFileFor(const juce::File& presetOverride, const juce::File& settingsOverride)
{
    if (settingsOverride != juce::File())
        return settingsOverride;
    return presetOverride != juce::File() ? presetOverride.getChildFile("settings.xml") : juce::File();
}
} // namespace

RacsoProcessor::RacsoProcessor(juce::File userPresetFolderOverride, juce::File settingsFileOverride)
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "RACso", createLayout()),
      snapshot_(apvts),
      presets_([this](const Patch& p) { applyPatch(p); },
               [this](const juce::String& name, const juce::String& category) { return capturePatch(name, category); },
               userPresetFolderOverride),
      settings_(settingsFileFor(userPresetFolderOverride, settingsFileOverride)),
      midiLearn_(*this)
{
    presets_.scan();
    midiLearn_.fromTree(juce::ValueTree::fromXml(settings_.get("midiLearn", juce::String()).toString()));
    midiLearn_.onMappingsChanged = [this]
    {
        settings_.set("midiLearn", midiLearn_.toTree().toXmlString());
        settings_.save();
    };
    presets_.onLoaded = [this](const juce::String& name)
    {
        // Standalone start-up restores this (restoreLastPatch); a DAW restores its own state instead.
        settings_.set("lastPatch", name);
        settings_.save();
    };
    keyboardState_.addListener(this);
    merged_.ensureSize(8192);
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) // none in some headless tests
        startTimerHz(30);
}

RacsoProcessor::~RacsoProcessor()
{
    // Stop the harmonic builder first: its job uses editMutex_ and the engine's WaveBank.
    shuttingDown_.store(true);
    builderWake_.signal();
    harmonicPool_.removeAllJobs(true, -1);
    stopTimer();
    keyboardState_.removeListener(this);
}

juce::AudioProcessorEditor* RacsoProcessor::createEditor()
{
    if (editorFactory)
        return editorFactory(*this);
    return new juce::GenericAudioProcessorEditor(*this);
}

void RacsoProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine_.prepare(sampleRate, samplesPerBlock);
    // Room for a dense block of host MIDI plus a full UI queue, so merging does not allocate.
    merged_.ensureSize(static_cast<size_t>(juce::jmax(8192, samplesPerBlock * 16)));
    // Notes queued while audio was stopped are stale: drop them at the first block (messages queued
    // after this point still play).
    uiDiscardCount_.store(uiMidi_.numReady(), std::memory_order_release);
}

void RacsoProcessor::releaseResources()
{
    uiDiscardCount_.store(uiMidi_.numReady(), std::memory_order_release);
}

double RacsoProcessor::getTailLengthSeconds() const
{
    auto value = [this](const char* id, float fallback)
    {
        const auto* v = apvts.getRawParameterValue(id);
        return v != nullptr ? v->load(std::memory_order_relaxed) : fallback;
    };
    constexpr double kMaxTail = 30.0;

    // Longest ring-out of the switched-on effects. The reverb decay is its RT60; the delay repeats
    // until the feedback has taken them 60 dB down (feedback is limited to 0.95).
    double fxTail = 0.0;
    if (value(pid::reverbOn, 0.0f) >= 0.5f)
        fxTail = std::max(fxTail, static_cast<double>(value(pid::reverbDecay, 2.5f)));
    if (value(pid::delayOn, 0.0f) >= 0.5f)
    {
        double timeL = value(pid::delayTimeL, 0.375f), timeR = value(pid::delayTimeR, 0.375f);
        if (value(pid::delaySync, 0.0f) >= 0.5f)
        {
            const double beat = 60.0 / std::max(40.0, static_cast<double>(value(pid::tempoInternal, 120.0f)));
            const auto last = static_cast<int>(Division::Count) - 1;
            timeL = beat * divisionBeats(static_cast<Division>(juce::jlimit(0, last, juce::roundToInt(value(pid::delayDivL, 0.0f)))));
            timeR = beat * divisionBeats(static_cast<Division>(juce::jlimit(0, last, juce::roundToInt(value(pid::delayDivR, 0.0f)))));
        }
        const double feedback = juce::jlimit(0.0, 0.95, static_cast<double>(value(pid::delayFeedback, 0.35f)));
        const double repeats = 1.0 + (feedback > 0.0 ? std::ceil(std::log(0.001) / std::log(feedback)) : 0.0);
        fxTail = std::max(fxTail, std::max(timeL, timeR) * repeats);
    }
    // The amp release plays out first; the effects ring on after it.
    return std::min(kMaxTail, static_cast<double>(value(pid::aenvRelease, 0.25f)) + fxTail);
}

void RacsoProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    buffer.clear();
    wasBypassed_ = true; // the next processBlock flushes whatever the engine still holds
    uiDiscardCount_.store(0, std::memory_order_relaxed);
    uiMidi_.discard(uiMidi_.numReady());
    releaseUiNotes_ = true; // the discarded messages may have held note-offs
}

bool UiMidiQueue::push(uint8_t status, uint8_t d1, uint8_t d2) noexcept
{
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    fifo_.prepareToWrite(1, start1, size1, start2, size2);
    if (size1 + size2 < 1)
        return false;
    messages_[static_cast<size_t>(size1 > 0 ? start1 : start2)] =
        static_cast<uint32_t>(status) | (static_cast<uint32_t>(d1) << 8) | (static_cast<uint32_t>(d2) << 16);
    fifo_.finishedWrite(1);
    return true;
}

void RacsoProcessor::handleNoteOn(juce::MidiKeyboardState*, int channel, int note, float velocity)
{
    const auto ch = static_cast<size_t>((channel - 1) & 0x0F), n = static_cast<size_t>(note & 0x7F);
    // Keep headroom so the note-off of every accepted, still-held note always fits: after this
    // note-on there must be a free slot for each held note's note-off, this one included.
    const int free = uiMidi_.freeSpace();
    const int held = static_cast<int>(uiNoteAccepted_.count()) + (uiNoteAccepted_.test(ch * 128 + n) ? 0 : 1);
    if (free < UiMidiQueue::kNoteOffHeadroom || free < held + 1)
    {
        uiNoteAccepted_.reset(ch * 128 + n);
        return;
    }
    const auto vel = static_cast<uint8_t>(juce::jlimit(1, 127, juce::roundToInt(velocity * 127.0f)));
    uiNoteAccepted_.set(ch * 128 + n, uiMidi_.push(static_cast<uint8_t>(0x90 | ch), static_cast<uint8_t>(n), vel));
}

void RacsoProcessor::handleNoteOff(juce::MidiKeyboardState*, int channel, int note, float)
{
    const auto ch = static_cast<size_t>((channel - 1) & 0x0F), n = static_cast<size_t>(note & 0x7F);
    if (!uiNoteAccepted_.test(ch * 128 + n)) // its note-on was refused: nothing to release
        return;
    uiNoteAccepted_.reset(ch * 128 + n);
    const bool queued = uiMidi_.push(static_cast<uint8_t>(0x80 | ch), static_cast<uint8_t>(n), 0);
    jassert(queued); // guaranteed by the note-on admission rule
    juce::ignoreUnused(queued);
}

void RacsoProcessor::sendPitchBend(float bipolar)
{
    const float b = juce::jlimit(-1.0f, 1.0f, bipolar);
    uiBend_.store(juce::jlimit(0, 16383, 8192 + juce::roundToInt(b * (b >= 0.0f ? 8191.0f : 8192.0f))), std::memory_order_relaxed);
}

void RacsoProcessor::sendModWheel(float unipolar)
{
    uiModWheel_.store(juce::jlimit(0, 127, juce::roundToInt(unipolar * 127.0f)), std::memory_order_relaxed);
}

bool RacsoProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void RacsoProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    HostTransport transport;
    if (auto* host = getPlayHead())
    {
        if (const auto pos = host->getPosition())
        {
            transport.playing = pos->getIsPlaying();
            if (const auto bpm = pos->getBpm())
                transport.bpm = *bpm;
            if (const auto ppq = pos->getPpqPosition())
                transport.ppqPosition = *ppq;
        }
    }

    // Program changes are loaded on the message thread, never here: just a lock-free atomic store
    // that the message-thread timer picks up (the last one in the block wins). Every CC goes to MIDI
    // learn first; one it consumes (mapped, or captured by an armed learn) never reaches the engine.
    bool learnConsumed = false;
    int capturedCC = -1; // (channel - 1) << 7 | cc of a CC captured by an armed learn in this block
    // A pedal held when CC 64 became learned would never see its release: release it once per
    // channel when CC 64 starts being consumed there (the flag resets while CC 64 is unmapped).
    uint16_t sustainOffNeeded = 0;
    for (int ch = 0; ch < 16; ++ch)
        if (!midiLearn_.isMapped(ch + 1, 64))
            sustainReleased_.reset(static_cast<size_t>(ch));
    for (const auto meta : midi)
    {
        if (meta.numBytes < 2)
            continue;
        const int type = meta.data[0] & 0xF0;
        if (type == 0xC0)
            pendingProgram_.store(meta.data[1] & 0x7F, std::memory_order_release);
        else if (type == 0xE0 && meta.numBytes >= 3)
        {
            const int v = ((meta.data[1] & 0x7F) | ((meta.data[2] & 0x7F) << 7)) - 8192;
            hostBend_.store(static_cast<float>(v) / (v >= 0 ? 8191.0f : 8192.0f), std::memory_order_relaxed);
            hostWheelSerial_.fetch_add(1, std::memory_order_release);
        }
        else if (type == 0xB0 && meta.numBytes >= 3)
        {
            const int channel = (meta.data[0] & 0x0F) + 1, cc = meta.data[1] & 0x7F, value = meta.data[2] & 0x7F;
            if (midiLearn_.consumes(channel, cc)) // never a channel-mode CC (>= 120)
            {
                if (!midiLearn_.isMapped(channel, cc))
                    capturedCC = (channel - 1) << 7 | cc; // captured by the armed learn
                if (cc == 64 && !sustainReleased_.test(static_cast<size_t>(channel - 1)))
                {
                    sustainReleased_.set(static_cast<size_t>(channel - 1));
                    sustainOffNeeded = static_cast<uint16_t>(sustainOffNeeded | (1u << (channel - 1)));
                }
                midiLearn_.handleCC(channel, cc, value);
                learnConsumed = true;
                continue;
            }
            if (cc == 1)
            {
                hostModWheel_.store(static_cast<float>(value) / 127.0f, std::memory_order_relaxed);
                hostWheelSerial_.fetch_add(1, std::memory_order_release);
            }
        }
    }

    // On-screen keyboard / wheels: merged at the start of the block into a buffer whose storage
    // was reserved up front (clear() keeps it), so this does not allocate in practice.
    if (const int stale = uiDiscardCount_.exchange(0, std::memory_order_acq_rel); stale > 0)
    {
        uiMidi_.discard(stale);
        releaseUiNotes_ = true;
    }
    if (wasBypassed_) // back from a host bypass: its note-offs were never seen
    {
        wasBypassed_ = false;
        engine_.flushAfterBypass();
    }
    juce::MidiBuffer* toEngine = &midi;
    const int bend = uiBend_.load(std::memory_order_relaxed);
    const int modWheel = uiModWheel_.load(std::memory_order_relaxed);
    if (learnConsumed || releaseUiNotes_ || uiMidi_.numReady() > 0 || bend != sentBend_ || modWheel != sentModWheel_)
    {
        merged_.clear();
        if (releaseUiNotes_) // note-offs for UI notes whose release may have been discarded
        {
            for (size_t i = 0; i < uiNoteSounding_.size(); ++i)
                if (uiNoteSounding_.test(i))
                {
                    const uint8_t off[3] = { static_cast<uint8_t>(0x80 | (i / 128)), static_cast<uint8_t>(i % 128), 0 };
                    merged_.addEvent(off, 3, 0);
                }
            uiNoteSounding_.reset();
            releaseUiNotes_ = false;
        }
        uiMidi_.drain([this](const uint8_t* bytes, int size)
                      {
                          const size_t key = static_cast<size_t>(bytes[0] & 0x0F) * 128 + (bytes[1] & 0x7F);
                          uiNoteSounding_.set(key, (bytes[0] & 0xF0) == 0x90 && bytes[2] > 0);
                          merged_.addEvent(bytes, size, 0);
                      });
        if (bend != sentBend_)
        {
            const uint8_t msg[3] = { 0xE0, static_cast<uint8_t>(bend & 0x7F), static_cast<uint8_t>((bend >> 7) & 0x7F) };
            merged_.addEvent(msg, 3, 0);
            sentBend_ = bend;
        }
        if (modWheel != sentModWheel_)
        {
            const uint8_t msg[3] = { 0xB0, 1, static_cast<uint8_t>(modWheel) };
            merged_.addEvent(msg, 3, 0);
            sentModWheel_ = modWheel;
        }
        for (int ch = 0; ch < 16; ++ch)
            if ((sustainOffNeeded >> ch) & 1u)
            {
                const uint8_t off[3] = { static_cast<uint8_t>(0xB0 | ch), 64, 0 };
                merged_.addEvent(off, 3, 0);
            }
        if (!learnConsumed)
        {
            merged_.addEvents(midi, 0, -1, 0);
        }
        else
        {
            // Host MIDI minus the CCs MIDI learn consumed. A CC is consumed when it is mapped or was
            // captured by a learn in this block; a mapping installed by the message thread between
            // the two passes can at worst drop that one CC from the engine.
            for (const auto meta : midi)
            {
                if (meta.numBytes >= 3 && (meta.data[0] & 0xF0) == 0xB0
                    && (capturedCC == ((meta.data[0] & 0x0F) << 7 | (meta.data[1] & 0x7F))
                        || midiLearn_.isMapped((meta.data[0] & 0x0F) + 1, meta.data[1] & 0x7F)))
                    continue;
                merged_.addEvent(meta.data, meta.numBytes, meta.samplePosition);
            }
        }
        toEngine = &merged_;
    }

    // While a patch fade is pending or running, keep rendering with the previous snapshot so the
    // fading voices are not switched to the new patch's waveforms / modes mid-fade.
    if (!engine_.patchFadeBusy())
        snapshot_.read(apvts);
    engine_.process(buffer, *toEngine, snapshot_, transport);
}

void RacsoProcessor::applyPatch(const Patch& patch)
{
    // The fade is requested after the new tables are built but before any value changes, so the
    // next block freezes the snapshot; the staged tables go live when the fade has ended.
    racso::applyPatch(patch, apvts, engine_.waveBank(), engine_.chordMemory(),
                      [this] { engine_.requestPatchFade(); });
}

Patch RacsoProcessor::capturePatch(const juce::String& name, const juce::String& category) const
{
    return racso::capturePatch(apvts, engine_.waveBank(), engine_.chordMemory(), name, category);
}

void RacsoProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    auto category = presets_.currentCategory();
    auto xml = patchToXml(capturePatch(presets_.currentName(), category.isEmpty() ? "User" : category));
    xml->createNewChildElement("State")->setAttribute("currentPreset", presets_.currentName());
    copyXmlToBinary(*xml, dest);
}

void RacsoProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr)
        return;
    juce::String warning;
    const auto patch = patchFromXml(*xml, warning);
    if (!patch)
        return;
    applyPatch(*patch);
    // A name that is not in the bank (a renamed / deleted preset) takes the patch's own category.
    if (const auto* state = xml->getChildByName("State"))
        presets_.setCurrentByName(state->getStringAttribute("currentPreset"), patch->category);
    else
        presets_.setCurrentByName(patch->name, patch->category);
}

void RacsoProcessor::handleProgramChange(int program)
{
    if (program >= 0 && program < presets_.size())
        presets_.load(program);
}

void RacsoProcessor::restoreLastPatch()
{
    const auto name = settings_.get("lastPatch", juce::String()).toString();
    int index = name.isNotEmpty() ? presets_.indexOf(name) : -1;
    if (index < 0)
        index = presets_.indexOf("Init");
    if (index >= 0)
        presets_.load(index);
}

void RacsoProcessor::dispatchPendingProgramChange()
{
    const int program = pendingProgram_.exchange(-1, std::memory_order_acq_rel);
    if (program >= 0)
        handleProgramChange(program);
}

void RacsoProcessor::setCustomHarmonics(int slot, const std::array<float, kCustomHarmonics>& harmonics)
{
    if (slot < 0 || slot >= kNumCustomWaves)
        return;

    {
        const std::lock_guard<std::mutex> lock(editMutex_);
        // Rebase the chain on the bank whenever something other than our own builds (a patch load)
        // published or staged a set since the chain last saw the bank.
        uint64_t newest = 0;
        auto bankHarmonics = engine_.waveBank().customHarmonics(&newest);
        if (!editChainValid_ || newest != editGeneration_)
        {
            editHarmonics_ = bankHarmonics;
            editGeneration_ = newest;
            editChainValid_ = true;
        }
        auto& row = editHarmonics_[static_cast<size_t>(slot)];
        for (size_t i = 0; i < row.size(); ++i)
            row[i] = harmonics[i];
        limitHarmonicPeak(row); // scaled, not clipped: a peak above 1 keeps the recipe's ratios
        buildRequested_ = true;
        if (!builderScheduled_ && !shuttingDown_.load())
        {
            builderScheduled_ = true;
            harmonicPool_.addJob([this] { runHarmonicBuilds(); });
        }
    }
    notifyNonParameterStateChanged(); // outside editMutex_
}

void RacsoProcessor::notifyNonParameterStateChanged()
{
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}

CustomWaveSet::Harmonics RacsoProcessor::editableCustomHarmonics() const
{
    const std::lock_guard<std::mutex> lock(editMutex_);
    uint64_t newest = 0;
    auto bankHarmonics = engine_.waveBank().customHarmonics(&newest);
    return editChainValid_ && newest == editGeneration_ ? editHarmonics_ : bankHarmonics;
}

bool RacsoProcessor::harmonicBuildsIdle() const
{
    const std::lock_guard<std::mutex> lock(editMutex_);
    return !buildRequested_ && !builderScheduled_;
}

void RacsoProcessor::runHarmonicBuilds()
{
    for (;;)
    {
        CustomWaveSet::Harmonics recipes;
        uint64_t basedOn = 0;
        {
            const std::lock_guard<std::mutex> lock(editMutex_);
            if (!buildRequested_ || shuttingDown_.load())
            {
                builderScheduled_ = false;
                return;
            }
            recipes = editHarmonics_; // the latest request; everything older is superseded
            basedOn = editGeneration_;
            buildRequested_ = false;
        }

        const auto started = juce::Time::getMillisecondCounterHiRes();
        auto set = makeCustomWaveSet(recipes); // heap only; the slow part, outside every lock
        harmonicBuilds_.fetch_add(1, std::memory_order_acq_rel);
        {
            // Publishing under editMutex_ keeps editGeneration_ in step with the bank. If a patch
            // was loaded meanwhile, the bank's newest generation has moved on and the publish is
            // refused (the patch is the latest action); the next edit rebases on the patch.
            const std::lock_guard<std::mutex> lock(editMutex_);
            if (const auto generation = engine_.waveBank().publishCustomIfNewest(std::move(set), basedOn); generation != 0)
                editGeneration_ = generation;
        }

        // Space builds out; edits arriving meanwhile coalesce into the next one.
        const auto elapsed = juce::Time::getMillisecondCounterHiRes() - started;
        if (elapsed < kMinHarmonicBuildIntervalMs && !shuttingDown_.load())
            builderWake_.wait(static_cast<double>(kMinHarmonicBuildIntervalMs) - elapsed);
    }
}

void RacsoProcessor::dispatchPendingMidiLearn() { midiLearn_.dispatchPending(); }

void RacsoProcessor::timerCallback()
{
    dispatchPendingProgramChange();
    dispatchPendingMidiLearn();
    // Frees wave sets the audio thread can no longer reach, whether superseded by patch loads or by
    // harmonic edits (the one GC driver).
    engine_.waveBank().collectGarbage();
}

} // namespace racso
