#include "plugin/Settings.h"

namespace racso
{
Settings::Settings(juce::File fileOverride)
    : file_(fileOverride == juce::File() ? file() : fileOverride), values_(readFile(file_))
{
}

juce::NamedValueSet Settings::readFile(const juce::File& f)
{
    juce::NamedValueSet values;
    if (!f.existsAsFile())
        return values;
    const auto root = juce::parseXML(f);
    if (root == nullptr || !root->hasTagName("RACsoSettings"))
        return values;
    for (const auto* e : root->getChildWithTagNameIterator("Value"))
    {
        const auto key = e->getStringAttribute("key");
        if (key.isEmpty())
            continue;
        const auto json = e->getStringAttribute("json").trim();
        const juce::var v = juce::JSON::fromString(json); // any JSON value; void on a parse error
        if (!v.isVoid() || json == "null")
            values.set(key, v);
    }
    return values;
}

juce::File Settings::file()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("RACso")
        .getChildFile("settings.xml");
}

juce::var Settings::get(const juce::String& key, juce::var def) const
{
    const juce::ScopedLock sl(lock_);
    if (const auto* v = values_.getVarPointer(key))
        return *v;
    return def;
}

void Settings::set(const juce::String& key, const juce::var& value)
{
    const juce::ScopedLock sl(lock_);
    values_.set(key, value);
    dirty_.addIfNotAlreadyThere(key);
}

void Settings::save()
{
    juce::XmlElement root("RACsoSettings");
    {
        const juce::ScopedLock sl(lock_);
        // Merge: the file's current keys (possibly written by another Settings object), overlaid
        // with the keys set through this one.
        auto merged = readFile(file_);
        for (const auto& key : dirty_)
            if (const auto* v = values_.getVarPointer(key))
                merged.set(key, *v);
        values_ = std::move(merged);
        for (const auto& nv : values_)
        {
            auto* e = root.createNewChildElement("Value");
            e->setAttribute("key", nv.name.toString());
            e->setAttribute("json", juce::JSON::toString(nv.value, true));
        }
        // Written under the lock so two saves through this object cannot interleave; on failure the
        // keys stay dirty and the next save tries again.
        if (file_.getParentDirectory().createDirectory().wasOk() && root.writeTo(file_))
            dirty_.clear();
    }
}
} // namespace racso
