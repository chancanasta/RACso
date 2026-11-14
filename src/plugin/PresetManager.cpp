#include "plugin/PresetManager.h"

#include <algorithm>
#include <cstring>

#include "RacsoFactoryPresetList.h"
#include "RacsoPresets.h"

namespace racso
{
namespace
{
juce::String readFactoryText(int binaryIndex)
{
    if (binaryIndex < 0 || binaryIndex >= RacsoPresets::namedResourceListSize)
        return {};
    int size = 0;
    const char* data = RacsoPresets::getNamedResource(RacsoPresets::namedResourceList[binaryIndex], size);
    return data != nullptr && size > 0 ? juce::String::fromUTF8(data, size) : juce::String();
}

juce::String categoryOf(const juce::XmlElement* root)
{
    if (root == nullptr)
        return "User";
    const auto c = root->getStringAttribute("category");
    return patchCategories().contains(c) ? c : juce::String("User");
}
} // namespace

PresetManager::PresetManager(ApplyFn apply, CaptureFn capture, juce::File userFolderOverride)
    : apply_(std::move(apply)), capture_(std::move(capture)),
      userFolder_(userFolderOverride == juce::File() ? defaultUserFolder() : userFolderOverride)
{
}

juce::File PresetManager::defaultUserFolder()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("RACso")
        .getChildFile("Presets");
}

juce::String PresetManager::legalName(const juce::String& name)
{
    return juce::File::createLegalFileName(name.trim()).trim();
}

void PresetManager::scan()
{
    std::vector<PresetInfo> list;

    for (const char* fileName : factory::kPresetFiles)
        for (int i = 0; i < RacsoPresets::namedResourceListSize; ++i)
        {
            const char* original = RacsoPresets::getNamedResourceOriginalFilename(RacsoPresets::namedResourceList[i]);
            if (original == nullptr || std::strcmp(original, fileName) != 0)
                continue;
            PresetInfo info;
            info.name = juce::File::createFileWithoutCheckingPath(fileName).getFileNameWithoutExtension();
            info.factory = true;
            info.binaryIndex = i;
            const auto root = juce::parseXML(readFactoryText(i));
            info.category = categoryOf(root.get());
            list.push_back(std::move(info));
            break;
        }

    if (userFolder_.isDirectory())
    {
        auto files = userFolder_.findChildFiles(juce::File::findFiles, false, juce::String("*") + kExtension);
        std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b) {
            return a.getFileNameWithoutExtension().compareIgnoreCase(b.getFileNameWithoutExtension()) < 0;
        });
        for (const auto& f : files)
        {
            PresetInfo info;
            info.name = f.getFileNameWithoutExtension();
            info.file = f;
            juce::XmlDocument doc(f);
            const auto root = doc.getDocumentElement(true); // the root's attributes are enough here
            info.category = categoryOf(root.get());
            list.push_back(std::move(info));
        }
    }

    const juce::ScopedLock sl(lock_);
    presets_ = std::move(list);
    selectLocked(currentName_, currentCategory_);
}

int PresetManager::size() const
{
    const juce::ScopedLock sl(lock_);
    return static_cast<int>(presets_.size());
}

const PresetInfo& PresetManager::at(int index) const
{
    const juce::ScopedLock sl(lock_);
    jassert(index >= 0 && index < static_cast<int>(presets_.size()));
    return presets_[static_cast<size_t>(std::clamp(index, 0, static_cast<int>(presets_.size()) - 1))];
}

int PresetManager::indexOf(const juce::String& name) const
{
    const juce::ScopedLock sl(lock_);
    for (size_t i = 0; i < presets_.size(); ++i)
        if (presets_[i].name == name)
            return static_cast<int>(i);
    return -1;
}

std::optional<Patch> PresetManager::read(int index, juce::String& warning) const
{
    PresetInfo info;
    {
        const juce::ScopedLock sl(lock_);
        if (index < 0 || index >= static_cast<int>(presets_.size()))
            return std::nullopt;
        info = presets_[static_cast<size_t>(index)];
    }
    const auto root = info.factory ? juce::parseXML(readFactoryText(info.binaryIndex)) : juce::parseXML(info.file);
    if (root == nullptr)
        return std::nullopt;
    return patchFromXml(*root, warning);
}

bool PresetManager::load(int index)
{
    juce::String warning;
    const auto patch = read(index, warning);
    if (!patch)
        return false;
    apply_(*patch);

    juce::String loadedName;
    {
        const juce::ScopedLock sl(lock_);
        if (index < static_cast<int>(presets_.size()))
        {
            current_ = index;
            currentName_ = presets_[static_cast<size_t>(index)].name;
            currentCategory_ = presets_[static_cast<size_t>(index)].category;
            loadedName = currentName_;
        }
        lastWarning_ = warning;
    }
    if (onLoaded && loadedName.isNotEmpty())
        onLoaded(loadedName);
    return true;
}

std::vector<int> PresetManager::filter(const juce::String& category, const juce::String& search) const
{
    const auto needle = search.trim();
    const bool anyCategory = category.isEmpty() || category == "All";
    std::vector<int> out;
    const juce::ScopedLock sl(lock_);
    for (size_t i = 0; i < presets_.size(); ++i)
    {
        const auto& p = presets_[i];
        if ((anyCategory || p.category == category) && (needle.isEmpty() || p.name.containsIgnoreCase(needle)))
            out.push_back(static_cast<int>(i));
    }
    return out;
}

bool PresetManager::isReservedName(const juce::String& name)
{
    // Windows treats these device names as reserved with or without an extension ("CON.txt").
    const auto base = name.trim().upToFirstOccurrenceOf(".", false, false).trim().toUpperCase();
    if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL")
        return true;
    return base.length() == 4 && (base.startsWith("COM") || base.startsWith("LPT")) && base[3] >= '1' && base[3] <= '9';
}

int PresetManager::findUser(const juce::String& name) const
{
    const auto n = name.trim();
    const juce::ScopedLock sl(lock_);
    for (size_t i = 0; i < presets_.size(); ++i)
        if (!presets_[i].factory && presets_[i].name.equalsIgnoreCase(n))
            return static_cast<int>(i);
    return -1;
}

juce::String PresetManager::nameError(const juce::String& name, int renamingIndex) const
{
    const auto n = legalName(name);
    if (n.isEmpty())
        return "Please enter a name.";
    if (isReservedName(n))
        return "\"" + n + "\" is reserved by Windows. Please choose another name.";
    const juce::ScopedLock sl(lock_);
    for (size_t i = 0; i < presets_.size(); ++i)
    {
        const auto& p = presets_[i];
        if (!p.name.equalsIgnoreCase(n))
            continue;
        if (p.factory)
            return "\"" + p.name + "\" is a factory preset. Please choose another name.";
        if (renamingIndex >= 0 && static_cast<int>(i) != renamingIndex)
            return "A preset named \"" + p.name + "\" already exists.";
    }
    return {};
}

bool PresetManager::saveUser(const juce::String& name, const juce::String& category)
{
    auto n = legalName(name);
    if (const auto error = nameError(n); error.isNotEmpty())
    {
        const juce::ScopedLock sl(lock_);
        lastError_ = error;
        return false;
    }
    if (const int existing = findUser(n); existing >= 0) // case-only difference: the same preset
    {
        const juce::ScopedLock sl(lock_);
        n = presets_[static_cast<size_t>(existing)].name;
    }
    {
        const juce::ScopedLock sl(lock_);
        lastError_ = "The preset could not be written.";
    }
    if (!userFolder_.isDirectory() && !userFolder_.createDirectory().wasOk())
        return false;

    const auto patch = capture_(n, category);
    const auto xml = patchToXml(patch);
    if (!xml->writeTo(userFolder_.getChildFile(n + kExtension)))
        return false;

    scan();
    const juce::ScopedLock sl(lock_);
    lastError_.clear();
    currentName_ = n;
    selectLocked(n, currentCategory_);
    return true;
}

bool PresetManager::renameUser(int index, const juce::String& newName)
{
    PresetInfo info;
    {
        const juce::ScopedLock sl(lock_);
        if (index < 0 || index >= static_cast<int>(presets_.size()) || presets_[static_cast<size_t>(index)].factory)
            return false;
        info = presets_[static_cast<size_t>(index)];
    }
    const auto n = legalName(newName);
    if (n == info.name)
        return true;
    if (const auto error = nameError(n, index); error.isNotEmpty())
    {
        const juce::ScopedLock sl(lock_);
        lastError_ = error;
        return false;
    }
    {
        const juce::ScopedLock sl(lock_);
        lastError_ = "The preset could not be renamed.";
    }

    const auto target = userFolder_.getChildFile(n + kExtension);
    if (target.exists() && target != info.file) // (File == is case-insensitive on Windows)
        return false;

    bool ok = false;
    if (auto xml = juce::parseXML(info.file); xml != nullptr && xml->hasTagName("RACsoPatch"))
    {
        xml->setAttribute("name", n);
        if (target == info.file) // case-only rename: write in place, then fix the file name's case
            ok = xml->writeTo(info.file) && info.file.moveFileTo(target);
        else
            ok = xml->writeTo(target) && info.file.deleteFile();
    }
    else
    {
        ok = info.file.moveFileTo(target);
    }
    if (!ok)
        return false;

    {
        const juce::ScopedLock sl(lock_);
        lastError_.clear();
        if (currentName_ == info.name)
            currentName_ = n;
    }
    scan();
    return true;
}

bool PresetManager::deleteUser(int index)
{
    PresetInfo info;
    {
        const juce::ScopedLock sl(lock_);
        if (index < 0 || index >= static_cast<int>(presets_.size()) || presets_[static_cast<size_t>(index)].factory)
            return false;
        info = presets_[static_cast<size_t>(index)];
    }
    if (!info.file.deleteFile())
        return false;
    scan();
    return true;
}

int PresetManager::current() const
{
    const juce::ScopedLock sl(lock_);
    return current_;
}

juce::String PresetManager::currentName() const
{
    const juce::ScopedLock sl(lock_);
    return currentName_;
}

juce::String PresetManager::currentCategory() const
{
    const juce::ScopedLock sl(lock_);
    return currentCategory_;
}

juce::String PresetManager::lastError() const
{
    const juce::ScopedLock sl(lock_);
    return lastError_;
}

juce::String PresetManager::lastWarning() const
{
    const juce::ScopedLock sl(lock_);
    return lastWarning_;
}

void PresetManager::next()
{
    const int n = size();
    if (n == 0)
        return;
    const int c = current();
    load(c < 0 ? 0 : (c + 1) % n);
}

void PresetManager::previous()
{
    const int n = size();
    if (n == 0)
        return;
    const int c = current();
    load(c < 0 ? n - 1 : (c - 1 + n) % n);
}

void PresetManager::setCurrentByName(const juce::String& name, const juce::String& fallbackCategory)
{
    const juce::ScopedLock sl(lock_);
    currentName_ = name;
    selectLocked(name, fallbackCategory);
}

void PresetManager::selectLocked(const juce::String& name, juce::String fallbackCategory)
{
    current_ = -1;
    currentCategory_ = std::move(fallbackCategory); // overwritten below when the name is in the bank
    for (size_t i = 0; i < presets_.size(); ++i)
        if (name.isNotEmpty() && presets_[i].name == name)
        {
            current_ = static_cast<int>(i);
            currentCategory_ = presets_[i].category;
            return;
        }
}
} // namespace racso
