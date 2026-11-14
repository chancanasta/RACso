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
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) // none in some headless tests
        startTimerHz(30);
}

RacsoProcessor::~RacsoProcessor()
{
    stopTimer();
}

void RacsoProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine_.prepare(sampleRate, samplesPerBlock);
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
        if (meta.numBytes >= 2 && (meta.data[0] & 0xF0) == 0xC0)
            pendingProgram_.store(meta.data[1] & 0x7F, std::memory_order_release);

    // While a patch fade is pending or running, keep rendering with the previous snapshot so the
    // fading voices are not switched to the new patch's waveforms / modes mid-fade.
    if (!engine_.patchFadeBusy())
        snapshot_.read(apvts);
    engine_.process(buffer, midi, snapshot_, transport);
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

juce::AudioProcessorEditor* RacsoProcessor::createEditor()
{
    // Temporary until the custom UI lands: JUCE's generic parameter editor.
    return new juce::GenericAudioProcessorEditor(*this);
}

} // namespace racso
