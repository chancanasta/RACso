#include "plugin/Settings.h"

namespace racso
{
Settings::Settings(juce::File fileOverride) : file_(fileOverride == juce::File() ? file() : fileOverride)
{
    if (!file_.existsAsFile())
        return;
    const auto root = juce::parseXML(file_);
    if (root == nullptr || !root->hasTagName("RACsoSettings"))
        return;
    for (const auto* e : root->getChildWithTagNameIterator("Value"))
    {
        const auto key = e->getStringAttribute("key");
        if (key.isEmpty())
            continue;
        const auto json = e->getStringAttribute("json").trim();
        const juce::var v = juce::JSON::fromString(json); // any JSON value; void on a parse error
        if (!v.isVoid() || json == "null")
            values_.set(key, v);
    }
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
}

void Settings::save()
{
    juce::XmlElement root("RACsoSettings");
    {
        const juce::ScopedLock sl(lock_);
        for (const auto& nv : values_)
        {
            auto* e = root.createNewChildElement("Value");
            e->setAttribute("key", nv.name.toString());
            e->setAttribute("json", juce::JSON::toString(nv.value, true));
        }
    }
    if (file_.getParentDirectory().createDirectory().wasOk())
        (void) root.writeTo(file_);
}
} // namespace racso
