#include "ui/popovers/PresetDialogs.h"

#include "plugin/Patch.h"
#include "plugin/PresetManager.h"

namespace racso
{
PresetDialogs::PresetDialogs(PresetManager& presets, juce::Component& parent, juce::LookAndFeel& lnf)
    : presets_(presets), parent_(parent), lnf_(lnf)
{
}

PresetDialogs::~PresetDialogs() { close(); }

std::unique_ptr<juce::AlertWindow> PresetDialogs::makeWindow(const juce::String& title, const juce::String& message) const
{
    auto w = std::make_unique<juce::AlertWindow>(title, message, juce::MessageBoxIconType::NoIcon, &parent_);
    w->setLookAndFeel(&lnf_);
    return w;
}

juce::String PresetDialogs::dialogTitle() const { return window_ != nullptr ? window_->getName() : juce::String(); }

void PresetDialogs::show(std::unique_ptr<juce::AlertWindow> window, Done done)
{
    close();
    window_ = std::move(window);
    done_ = std::move(done);
    auto* raw = window_.get();
    // Not deleted when dismissed: window_ owns it, so it can never outlive this object (or the look
    // and feel it uses). The callback finds out through the weak reference whether we still exist.
    window_->enterModalState(true,
                             juce::ModalCallbackFunction::create(
                                 [weak = juce::WeakReference<PresetDialogs>(this), raw](int result)
                                 {
                                     if (weak != nullptr)
                                         weak->complete(raw, result);
                                 }),
                             false);
}

void PresetDialogs::complete(juce::AlertWindow* window, int result)
{
    if (window == nullptr || window != window_.get()) // stale (already completed or replaced)
        return;
    auto owned = std::move(window_); // alive while `done` reads its fields
    auto done = std::move(done_);
    done_ = nullptr;
    if (done)
        done(result, *owned); // may show the next dialog (into window_)
}

void PresetDialogs::close()
{
    done_ = nullptr;
    window_.reset();
}

void PresetDialogs::respond(int result)
{
    if (window_ == nullptr)
        return;
    auto* w = window_.get();
    w->exitModalState(result); // its own (asynchronous) callback then finds it already completed
    complete(w, result);
}

void PresetDialogs::showError(const juce::String& text)
{
    auto w = makeWindow("Can't Save Preset", text);
    w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey), juce::KeyPress(juce::KeyPress::escapeKey));
    show(std::move(w), {});
}

void PresetDialogs::saveCurrent()
{
    const int index = presets_.current();
    if (index >= 0 && index < presets_.size() && !presets_.at(index).factory)
    {
        const auto info = presets_.at(index); // copy: saveUser() rescans the list
        save(info.name, info.category);
        return;
    }
    saveAs();
}

void PresetDialogs::saveAs()
{
    auto w = makeWindow("Save Preset", "Save the current sound as a user preset.");
    const auto current = presets_.currentName();
    const int index = presets_.current();
    const bool fromFactory = index >= 0 && index < presets_.size() && presets_.at(index).factory;
    w->addTextEditor("name", current.isEmpty() ? juce::String("New Preset") : (fromFactory ? current + " Copy" : current), "Name");
    w->addComboBox("category", patchCategories(), "Category");
    auto* combo = w->getComboBoxComponent("category");
    const int cat = patchCategories().indexOf(presets_.currentCategory());
    combo->setSelectedItemIndex(cat >= 0 ? cat : patchCategories().indexOf("User"), juce::dontSendNotification);
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    show(std::move(w), [this](int result, juce::AlertWindow& window)
         {
             if (result != 1)
                 return;
             const auto name = window.getTextEditorContents("name").trim();
             const auto* box = window.getComboBoxComponent("category");
             const auto category = box != nullptr && box->getText().isNotEmpty() ? box->getText() : juce::String("User");
             requestSave(name, category);
         });
}

void PresetDialogs::requestSave(const juce::String& name, const juce::String& category)
{
    if (const auto error = presets_.nameError(name); error.isNotEmpty())
    {
        showError(error);
        return;
    }
    const int existing = presets_.findUser(name);
    if (existing < 0)
    {
        save(name, category);
        return;
    }
    const auto existingName = presets_.at(existing).name;
    auto w = makeWindow("Overwrite Preset?", "A user preset named \"" + existingName + "\" already exists.\nDo you want to replace it?");
    w->addButton("Overwrite", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    show(std::move(w), [this, existingName, category](int result, juce::AlertWindow&)
         {
             if (result == 1)
                 save(existingName, category);
         });
}

void PresetDialogs::save(const juce::String& name, const juce::String& category)
{
    if (!presets_.saveUser(name, category))
    {
        showError(presets_.lastError().isNotEmpty() ? presets_.lastError() : juce::String("The preset could not be saved."));
        return;
    }
    if (onMessage)
        onMessage("Saved", presets_.currentName());
    if (onPresetsChanged)
        onPresetsChanged();
}

void PresetDialogs::rename(int index)
{
    if (index < 0 || index >= presets_.size() || presets_.at(index).factory)
        return;
    const auto oldName = presets_.at(index).name;
    auto w = makeWindow("Rename Preset", "Enter a new name for \"" + oldName + "\".");
    w->addTextEditor("name", oldName, "Name");
    w->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    show(std::move(w), [this, oldName](int result, juce::AlertWindow& window)
         {
             if (result != 1)
                 return;
             const int i = presets_.indexOf(oldName); // the list may have been rescanned meanwhile
             const auto newName = window.getTextEditorContents("name").trim();
             if (i < 0 || !presets_.renameUser(i, newName))
             {
                 auto err = makeWindow("Can't Rename Preset",
                                       presets_.lastError().isNotEmpty() ? presets_.lastError() : juce::String("The preset could not be renamed."));
                 err->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey), juce::KeyPress(juce::KeyPress::escapeKey));
                 show(std::move(err), {});
                 return;
             }
             if (onMessage)
                 onMessage("Renamed", newName);
             if (onPresetsChanged)
                 onPresetsChanged();
         });
}

void PresetDialogs::confirmDelete(int index)
{
    if (index < 0 || index >= presets_.size() || presets_.at(index).factory)
        return;
    const auto name = presets_.at(index).name;
    auto w = makeWindow("Delete Preset?", "Delete the user preset \"" + name + "\"?\nThis cannot be undone.");
    w->addButton("Delete", 1);
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey), juce::KeyPress(juce::KeyPress::returnKey));
    show(std::move(w), [this, name](int result, juce::AlertWindow&)
         {
             if (result != 1)
                 return;
             const int i = presets_.indexOf(name);
             if (i >= 0 && presets_.deleteUser(i))
             {
                 if (onMessage)
                     onMessage("Deleted", name);
                 if (onPresetsChanged)
                     onPresetsChanged();
             }
         });
}
} // namespace racso
