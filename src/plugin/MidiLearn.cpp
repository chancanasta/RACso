#include "plugin/MidiLearn.h"

namespace racso
{
MidiLearn::MidiLearn(juce::AudioProcessor& processor)
{
    for (auto* p : processor.getParameters())
        params_.push_back(dynamic_cast<juce::RangedAudioParameter*>(p));
    jassert(params_.size() < 32767);
    for (auto& t : table_)
        t.store(-1, std::memory_order_relaxed);
}

int MidiLearn::indexOf(const juce::String& paramId) const
{
    for (size_t i = 0; i < params_.size(); ++i)
        if (params_[i] != nullptr && params_[i]->paramID == paramId)
            return static_cast<int>(i);
    return -1;
}

void MidiLearn::arm(const juce::String& paramId)
{
    armed_.store(indexOf(paramId), std::memory_order_release);
}

void MidiLearn::disarm() { armed_.store(-1, std::memory_order_release); }

juce::String MidiLearn::armedParam() const
{
    const int i = armed_.load(std::memory_order_acquire);
    return i >= 0 && params_[static_cast<size_t>(i)] != nullptr ? params_[static_cast<size_t>(i)]->paramID : juce::String();
}

bool MidiLearn::push(const Event& e) noexcept
{
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    fifo_.prepareToWrite(1, start1, size1, start2, size2);
    if (size1 + size2 < 1)
        return false;
    events_[static_cast<size_t>(size1 > 0 ? start1 : start2)] = e;
    fifo_.finishedWrite(1);
    return true;
}

void MidiLearn::handleCC(int channel, int cc, int value) noexcept
{
    if (channel < 1 || channel > kChannels || !isLearnable(cc))
        return; // channel-mode CCs are never captured or mapped
    const auto v = static_cast<uint8_t>(juce::jlimit(0, 127, value));

    if (armed_.load(std::memory_order_acquire) >= 0)
    {
        // Capture: claim the armed parameter; give it back if the FIFO cannot take the event (the
        // learn then stays armed for the next CC).
        const int param = armed_.exchange(-1, std::memory_order_acq_rel);
        if (param >= 0)
        {
            if (push({ EventType::Learned, static_cast<uint8_t>(channel), static_cast<uint8_t>(cc), v, static_cast<int16_t>(param) }))
                return;
            int expected = -1;
            armed_.compare_exchange_strong(expected, param, std::memory_order_acq_rel);
            return;
        }
    }

    const int param = table_[static_cast<size_t>(slot(channel, cc))].load(std::memory_order_acquire);
    if (param >= 0)
        push({ EventType::Value, static_cast<uint8_t>(channel), static_cast<uint8_t>(cc), v, static_cast<int16_t>(param) });
}

bool MidiLearn::isMapped(int channel, int cc) const noexcept
{
    if (channel < 1 || channel > kChannels || !isLearnable(cc))
        return false;
    return table_[static_cast<size_t>(slot(channel, cc))].load(std::memory_order_acquire) >= 0;
}

bool MidiLearn::removeParam(int param)
{
    bool removed = false;
    for (auto& t : table_)
        if (t.load(std::memory_order_relaxed) == param)
        {
            t.store(-1, std::memory_order_release);
            removed = true;
        }
    return removed;
}

bool MidiLearn::install(int param, int channel, int cc)
{
    if (channel < 1 || channel > kChannels || !isLearnable(cc))
        return false;
    removeParam(param); // one CC per parameter
    table_[static_cast<size_t>(slot(channel, cc))].store(static_cast<int16_t>(param), std::memory_order_release); // one parameter per CC
    return true;
}

void MidiLearn::changed()
{
    if (onMappingsChanged)
        onMappingsChanged();
}

void MidiLearn::clear(const juce::String& paramId)
{
    const int param = indexOf(paramId);
    if (param >= 0 && removeParam(param))
        changed();
}

void MidiLearn::clearAll()
{
    bool any = false;
    for (auto& t : table_)
        if (t.exchange(-1, std::memory_order_acq_rel) >= 0)
            any = true;
    if (any)
        changed();
}

std::optional<MidiLearn::Mapping> MidiLearn::mappingFor(const juce::String& paramId) const
{
    const int param = indexOf(paramId);
    if (param < 0)
        return std::nullopt;
    for (size_t i = 0; i < table_.size(); ++i)
        if (table_[i].load(std::memory_order_relaxed) == param)
            return Mapping { static_cast<int>(i) / kControllers + 1, static_cast<int>(i) % kControllers };
    return std::nullopt;
}

juce::ValueTree MidiLearn::toTree() const
{
    juce::ValueTree tree("MidiLearn");
    for (size_t i = 0; i < table_.size(); ++i)
    {
        const int param = table_[i].load(std::memory_order_relaxed);
        if (param < 0 || params_[static_cast<size_t>(param)] == nullptr)
            continue;
        juce::ValueTree map("Map");
        map.setProperty("param", params_[static_cast<size_t>(param)]->paramID, nullptr);
        map.setProperty("channel", static_cast<int>(i) / kControllers + 1, nullptr);
        map.setProperty("cc", static_cast<int>(i) % kControllers, nullptr);
        tree.appendChild(map, nullptr);
    }
    return tree;
}

void MidiLearn::fromTree(const juce::ValueTree& tree)
{
    for (auto& t : table_)
        t.store(-1, std::memory_order_release);
    if (!tree.hasType("MidiLearn"))
        return;
    for (const auto& map : tree)
    {
        if (!map.hasType("Map"))
            continue;
        const int param = indexOf(map.getProperty("param").toString());
        const int channel = map.getProperty("channel", 0);
        const int cc = map.getProperty("cc", -1);
        if (param < 0)
            continue;
        install(param, channel, cc); // refuses bad channels and channel-mode CCs (dropped on load)
    }
}

bool MidiLearn::dispatchPending()
{
    bool mappingChanged = false;
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    fifo_.prepareToRead(fifo_.getNumReady(), start1, size1, start2, size2);
    const auto handle = [&](const Event& e)
    {
        if (e.param < 0 || static_cast<size_t>(e.param) >= params_.size())
            return;
        auto* p = params_[static_cast<size_t>(e.param)];
        if (e.type == EventType::Learned && install(e.param, e.channel, e.cc))
            mappingChanged = true;
        if (p != nullptr)
            p->setValueNotifyingHost(static_cast<float>(e.value) / 127.0f);
    };
    for (int i = 0; i < size1; ++i)
        handle(events_[static_cast<size_t>(start1 + i)]);
    for (int i = 0; i < size2; ++i)
        handle(events_[static_cast<size_t>(start2 + i)]);
    fifo_.finishedRead(size1 + size2);
    if (mappingChanged)
        changed();
    return mappingChanged;
}
} // namespace racso
