#include "plugin/Patch.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <functional>
#include <set>
#include <string>
#include <system_error>

#include "dsp/ChordMemory.h"
#include "dsp/Params.h"

namespace racso
{
namespace
{
constexpr const char* kRootTag = "RACsoPatch";
// Sanity bound only: tables are peak-normalised, so the scale of a recipe does not matter (the
// default recipes reach ~2).
constexpr float kMaxHarmonicMagnitude = 16.0f;

juce::String floatToString(float v)
{
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof(buf), v); // shortest exact round trip
    return r.ec == std::errc() ? juce::String(buf, static_cast<size_t>(r.ptr - buf)) : juce::String("0");
}

std::optional<float> parseFloat(const juce::String& text)
{
    const std::string s = text.trim().toStdString();
    if (s.empty())
        return std::nullopt;
    float v = 0.0f;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc() || r.ptr != s.data() + s.size() || !std::isfinite(v))
        return std::nullopt;
    return v;
}

std::optional<int> parseInt(const juce::String& text)
{
    const std::string s = text.trim().toStdString();
    int v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (s.empty() || r.ec != std::errc() || r.ptr != s.data() + s.size())
        return std::nullopt;
    return v;
}

juce::StringArray tokens(const juce::String& text)
{
    auto t = juce::StringArray::fromTokens(text, " \t\r\n,", "");
    t.removeEmptyStrings();
    return t;
}

// Throw-away host so the frozen parameter layout can be enumerated.
class LayoutHost final : public juce::AudioProcessor
{
public:
    LayoutHost() : apvts(*this, nullptr, "RACso", createLayout()) {}
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    const juce::String getName() const override { return "LayoutHost"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}

    juce::AudioProcessorValueTreeState apvts;
};

const std::set<juce::String>& knownParameterIds()
{
    static const std::set<juce::String> ids = [] {
        std::set<juce::String> s;
        LayoutHost host;
        for (auto* p : host.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p))
                s.insert(rp->paramID);
        return s;
    }();
    return ids;
}
} // namespace

std::unique_ptr<juce::XmlElement> patchToXml(const Patch& p)
{
    auto root = std::make_unique<juce::XmlElement>(kRootTag);
    root->setAttribute("version", kPatchFormatVersion);
    root->setAttribute("name", p.name);
    root->setAttribute("category", p.category);
    root->setAttribute("author", p.author);

    auto* params = root->createNewChildElement("Params");
    for (const auto& [id, value] : p.params)
    {
        auto* e = params->createNewChildElement("P");
        e->setAttribute("id", id);
        e->setAttribute("v", floatToString(value));
    }

    auto* waves = root->createNewChildElement("Waves");
    for (size_t slot = 0; slot < p.customHarmonics.size(); ++slot)
    {
        juce::StringArray h;
        for (const float v : p.customHarmonics[slot])
            h.add(floatToString(v));
        auto* e = waves->createNewChildElement("W");
        e->setAttribute("slot", static_cast<int>(slot) + 1);
        e->setAttribute("h", h.joinIntoString(" "));
    }

    juce::StringArray chord;
    for (const int i : p.chordIntervals)
        chord.add(juce::String(i));
    root->createNewChildElement("Chord")->setAttribute("i", chord.joinIntoString(" "));
    return root;
}

std::optional<Patch> patchFromXml(const juce::XmlElement& xml, juce::String& warning)
{
    warning.clear();
    if (!xml.hasTagName(kRootTag))
        return std::nullopt;
    const auto version = parseInt(xml.getStringAttribute("version"));
    if (!version || *version < 1)
        return std::nullopt;

    Patch p;
    p.formatVersion = *version;
    p.name = xml.getStringAttribute("name");
    p.category = xml.getStringAttribute("category");
    if (!patchCategories().contains(p.category))
        p.category = "User";
    p.author = xml.getStringAttribute("author");
    if (*version > kPatchFormatVersion)
        warning = "This patch was saved by a newer version of RACso (format " + juce::String(*version)
                + "); settings this version does not know were ignored.";

    const auto& known = knownParameterIds();
    if (const auto* params = xml.getChildByName("Params"))
        for (const auto* e : params->getChildWithTagNameIterator("P"))
        {
            const auto id = e->getStringAttribute("id");
            if (known.count(id) == 0)
                continue;
            if (const auto v = parseFloat(e->getStringAttribute("v")))
                p.params[id] = *v;
        }

    if (const auto* waves = xml.getChildByName("Waves"))
        for (const auto* e : waves->getChildWithTagNameIterator("W"))
        {
            const auto slot = parseInt(e->getStringAttribute("slot"));
            if (!slot || *slot < 1 || *slot > static_cast<int>(p.customHarmonics.size()))
                continue;
            auto& dst = p.customHarmonics[static_cast<size_t>(*slot - 1)];
            dst.fill(0.0f);
            const auto t = tokens(e->getStringAttribute("h"));
            for (int i = 0; i < std::min(t.size(), static_cast<int>(dst.size())); ++i)
                dst[static_cast<size_t>(i)] = std::clamp(parseFloat(t[i]).value_or(0.0f), -kMaxHarmonicMagnitude, kMaxHarmonicMagnitude);
        }

    if (const auto* chord = xml.getChildByName("Chord"))
        for (const auto& tok : tokens(chord->getStringAttribute("i")))
        {
            if (static_cast<int>(p.chordIntervals.size()) >= ChordMemory::kMaxIntervals)
                break;
            if (const auto i = parseInt(tok); i && *i >= 0 && *i <= 127)
                p.chordIntervals.push_back(*i);
        }

    return p;
}

Patch capturePatch(const juce::AudioProcessorValueTreeState& apvts, const WaveBank& bank,
                   const ChordMemory& chord, juce::String name, juce::String category)
{
    Patch p;
    p.name = std::move(name);
    p.category = patchCategories().contains(category) ? std::move(category) : juce::String("User");
    for (auto* param : apvts.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(param))
            p.params[rp->paramID] = rp->convertFrom0to1(rp->getValue());
    p.customHarmonics = bank.customHarmonics();
    p.chordIntervals = chord.copyIntervals();
    return p;
}

void applyPatch(const Patch& p, juce::AudioProcessorValueTreeState& apvts, WaveBank& bank, ChordMemory& chord,
                const std::function<void()>& beforeChange)
{
    // Build the new tables first (slow, allocates) so the fade requested by beforeChange is not
    // spent waiting for them.
    std::unique_ptr<CustomWaveSet> waves;
    if (bank.customHarmonics() != p.customHarmonics)
        waves = makeCustomWaveSet(p.customHarmonics);

    if (beforeChange)
        beforeChange();

    for (auto* param : apvts.processor.getParameters())
    {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*>(param);
        if (rp == nullptr)
            continue;
        const auto it = p.params.find(rp->paramID);
        const float norm = (it != p.params.end() && std::isfinite(it->second)) ? rp->convertTo0to1(it->second)
                                                                                : rp->getDefaultValue();
        if (rp->getValue() != norm)
            rp->setValueNotifyingHost(norm);
    }

    if (waves != nullptr)
    {
        bank.collectGarbage();
        bank.stageCustom(std::move(waves)); // the engine swaps it in once its patch fade has ended
    }

    chord.setIntervals(p.chordIntervals);
}
} // namespace racso
