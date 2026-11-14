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

    // Called (message thread, no lock held) with the preset's name after every successful load().
    std::function<void(const juce::String& name)> onLoaded;

    // userFolderOverride: tests; empty -> %USERPROFILE%\Documents\RACso\Presets. Call scan() after.
    PresetManager(ApplyFn apply, CaptureFn capture, juce::File userFolderOverride = {});

    static juce::File defaultUserFolder();

    void scan();
    int size() const;
    const PresetInfo& at(int index) const;
    int indexOf(const juce::String& name) const; // first match (factory before user), or -1

    // Indices of the presets in `category` ("All" or empty: every category) whose name contains
    // `search` (trimmed, case-insensitive; empty matches all), in list order.
    std::vector<int> filter(const juce::String& category, const juce::String& search) const;

    // Name rules for user presets (names are file names, compared case-insensitively as on Windows):
    // never empty, never a Windows reserved device name (CON, PRN, AUX, NUL, COM1-9, LPT1-9, also
    // with an extension), never a factory preset's name. nameError() returns the reason a name
    // cannot be used (empty: it can). For a rename (renamingIndex >= 0) a clash with another user
    // preset is an error too; for a save it means "overwrite that preset" (the UI asks first).
    juce::String nameError(const juce::String& name, int renamingIndex = -1) const;
    static bool isReservedName(const juce::String& name);
    int findUser(const juce::String& name) const; // user preset with this name (case-insensitive), or -1

    bool load(int index);
    // Writes the current sound as a user preset. A name that differs from an existing user preset's
    // only in case overwrites that preset and keeps its name. False (see lastError()) when the
    // name is not allowed (nameError) or the file cannot be written.
    bool saveUser(const juce::String& name, const juce::String& category);
    bool renameUser(int index, const juce::String& newName); // false: not allowed (lastError()) / failed
    bool deleteUser(int index);
    juce::File userFolder() const { return userFolder_; }

    int current() const; // -1: none (e.g. after a manual state recall of an unknown preset)
    juce::String currentName() const;
    juce::String currentCategory() const;
    void next();     // wraps
    void previous(); // wraps

    // State recall: remembers the name and selects the matching preset if there is one (its category
    // then wins). Without a match the category becomes `fallbackCategory` (the recalled patch's own;
    // empty if unknown), never the previous preset's.
    void setCurrentByName(const juce::String& name, const juce::String& fallbackCategory = {});

    // Reads and parses preset `index` without applying it.
    std::optional<Patch> read(int index, juce::String& warning) const;

    juce::String lastWarning() const;
    juce::String lastError() const; // why the last saveUser / renameUser failed

private:
    static juce::String legalName(const juce::String& name);
    void selectLocked(const juce::String& name, juce::String fallbackCategory);

    ApplyFn apply_;
    CaptureFn capture_;
    juce::File userFolder_;
    mutable juce::CriticalSection lock_;
    std::vector<PresetInfo> presets_;
    int current_ = -1;
    juce::String currentName_, currentCategory_, lastWarning_, lastError_;
};
} // namespace racso
