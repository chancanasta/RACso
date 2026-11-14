#pragma once

#include <juce_core/juce_core.h>

namespace racso
{
// Small persistent key/value store: %APPDATA%\RACso\settings.xml
//   <RACsoSettings><Value key="zoom" json="1.25"/>...</RACsoSettings>
// Values are stored as JSON so their type (int / double / bool / string / array / object)
// survives a save and reload. A missing or malformed file yields an empty store.
// Thread-safe (internal lock); never use from the audio thread (file I/O).
class Settings
{
public:
    // fileOverride: tests; empty -> file(). The file is read here.
    explicit Settings(juce::File fileOverride = {});

    static juce::File file();

    juce::var get(const juce::String& key, juce::var def) const;
    void set(const juce::String& key, const juce::var& value);
    void save(); // creates the folder if needed; failures are ignored (settings are best-effort)

    juce::File location() const { return file_; }

private:
    juce::File file_;
    mutable juce::CriticalSection lock_;
    juce::NamedValueSet values_;
};
} // namespace racso
