#pragma once

#include <functional>
#include <vector>

#include <juce_audio_processors/juce_audio_processors.h>

#include "plugin/Patch.h"

namespace racso
{
struct PresetInfo
{
    juce::String name, category;
    bool factory = false;
    juce::File file;      // user presets
    int binaryIndex = -1; // factory presets: index into RacsoPresets::namedResourceList
};

// Factory presets (embedded binary data, shipped order) followed by the user presets
// (<userFolder>/*.racso, alphabetical, case-insensitive). A preset's name is its file name
// without the extension.
//
// Threading: everything runs on the message thread except setCurrentByName(), which
// setStateInformation may call from another (non-audio) thread; the list and the current
// selection are guarded by a lock that the audio thread never takes. at() returns a reference
// into the list and must only be used on the message thread.
class PresetManager
{
public:
    using ApplyFn = std::function<void(const Patch&)>;
    using CaptureFn = std::function<Patch(const juce::String& name, const juce::String& category)>;

    static constexpr const char* kExtension = ".racso";

    // userFolderOverride: tests; empty -> %USERPROFILE%\Documents\RACso\Presets. Call scan() after.
    PresetManager(ApplyFn apply, CaptureFn capture, juce::File userFolderOverride = {});

    static juce::File defaultUserFolder();

    void scan();
    int size() const;
    const PresetInfo& at(int index) const;
    int indexOf(const juce::String& name) const; // first match (factory before user), or -1

    bool load(int index);
    bool saveUser(const juce::String& name, const juce::String& category); // overwrites same name
    bool renameUser(int index, const juce::String& newName);
    bool deleteUser(int index);
    juce::File userFolder() const { return userFolder_; }

    int current() const; // -1: none (e.g. after a manual state recall of an unknown preset)
    juce::String currentName() const;
    juce::String currentCategory() const;
    void next();     // wraps
    void previous(); // wraps

    // State recall: remembers the name and selects the matching preset if there is one.
    void setCurrentByName(const juce::String& name);

    // Reads and parses preset `index` without applying it.
    std::optional<Patch> read(int index, juce::String& warning) const;

    juce::String lastWarning() const;

private:
    static juce::String legalName(const juce::String& name);
    void selectLocked(const juce::String& name);

    ApplyFn apply_;
    CaptureFn capture_;
    juce::File userFolder_;
    mutable juce::CriticalSection lock_;
    std::vector<PresetInfo> presets_;
    int current_ = -1;
    juce::String currentName_, currentCategory_, lastWarning_;
};
} // namespace racso
