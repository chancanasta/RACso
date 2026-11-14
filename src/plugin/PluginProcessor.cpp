#include "PluginProcessor.h"

namespace racso
{

RacsoProcessor::RacsoProcessor(juce::File userPresetFolderOverride)
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "RACso", createLayout()),
      snapshot_(apvts),
      presets_([this](const Patch& p) { applyPatch(p); },
               [this](const juce::String& name, const juce::String& category) { return capturePatch(name, category); },
               userPresetFolderOverride)
{
    presets_.scan();
    keyboardState_.addListener(this);
    merged_.ensureSize(8192);
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) // none in some headless tests
        startTimerHz(30);
}

RacsoProcessor::~RacsoProcessor()
{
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
    const auto vel = static_cast<uint8_t>(juce::jlimit(1, 127, juce::roundToInt(velocity * 127.0f)));
    uiMidi_.push(static_cast<uint8_t>(0x90 | ((channel - 1) & 0x0F)), static_cast<uint8_t>(note & 0x7F), vel);
}

void RacsoProcessor::handleNoteOff(juce::MidiKeyboardState*, int channel, int note, float)
{
    uiMidi_.push(static_cast<uint8_t>(0x80 | ((channel - 1) & 0x0F)), static_cast<uint8_t>(note & 0x7F), 0);
}

void RacsoProcessor::sendPitchBend(float bipolar)
{
    const float b = juce::jlimit(-1.0f, 1.0f, bipolar);
    const int v = juce::jlimit(0, 16383, 8192 + juce::roundToInt(b * (b >= 0.0f ? 8191.0f : 8192.0f)));
    uiMidi_.push(0xE0, static_cast<uint8_t>(v & 0x7F), static_cast<uint8_t>((v >> 7) & 0x7F));
}

void RacsoProcessor::sendModWheel(float unipolar)
{
    uiMidi_.push(0xB0, 1, static_cast<uint8_t>(juce::jlimit(0, 127, juce::roundToInt(unipolar * 127.0f))));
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
    // that the message-thread timer picks up (the last one in the block wins).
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
        else if (type == 0xB0 && meta.numBytes >= 3 && meta.data[1] == 1)
        {
            hostModWheel_.store(static_cast<float>(meta.data[2] & 0x7F) / 127.0f, std::memory_order_relaxed);
            hostWheelSerial_.fetch_add(1, std::memory_order_release);
        }
    }

    // On-screen keyboard / wheels: merged at the start of the block into a buffer whose storage
    // was reserved up front (clear() keeps it), so this does not allocate in practice.
    juce::MidiBuffer* toEngine = &midi;
    if (uiMidi_.numReady() > 0)
    {
        merged_.clear();
        uiMidi_.drain([this](const uint8_t* bytes, int size) { merged_.addEvent(bytes, size, 0); });
        merged_.addEvents(midi, 0, -1, 0);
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
    if (const auto* state = xml->getChildByName("State"))
        presets_.setCurrentByName(state->getStringAttribute("currentPreset"));
    else
        presets_.setCurrentByName(patch->name);
}

void RacsoProcessor::handleProgramChange(int program)
{
    if (program >= 0 && program < presets_.size())
        presets_.load(program);
}

void RacsoProcessor::dispatchPendingProgramChange()
{
    const int program = pendingProgram_.exchange(-1, std::memory_order_acq_rel);
    if (program >= 0)
        handleProgramChange(program);
}

void RacsoProcessor::timerCallback()
{
    dispatchPendingProgramChange();
    engine_.waveBank().collectGarbage(); // frees wave sets the audio thread can no longer reach
}

} // namespace racso
