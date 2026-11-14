#pragma once

#include <memory>
#include <vector>

#include "ui/popovers/OverlayCard.h"

namespace racso
{
class PresetManager;
class PresetDialogs;

// Preset browser (overlay card): category chips (All + the 7 categories), a search box
// (case-insensitive substring of the name), and a list of rows (name, category, FACTORY / USER
// badge; the current preset is marked). Double-click or Return loads a row. SAVE / SAVE AS / RENAME /
// DELETE go through the shared PresetDialogs (rename / delete are enabled for user presets only;
// delete asks first). Filtering is PresetManager::filter.
class PatchBrowser final : public OverlayCard, private juce::ListBoxModel
{
public:
    static constexpr int kPrefW = 680, kPrefH = 480; // reference (panel) pixels
    static constexpr int kRowH = 26;

    PatchBrowser(PresetManager&, PresetDialogs&);
    ~PatchBrowser() override;

    juce::StringArray categories() const; // chip labels: "All" + patchCategories()
    void setCategory(const juce::String&);
    juce::String category() const { return category_; }
    void setSearch(const juce::String&);
    void refresh(); // re-reads the preset list (after a save / rename / delete elsewhere)

    const std::vector<int>& visibleRows() const noexcept { return rows_; } // preset indices shown
    juce::String rowText(int row) const;
    juce::String rowBadge(int row) const; // "FACTORY" / "USER"
    void selectRow(int row);
    void rowDoubleClicked(int row); // loads it
    void loadRow(int row);

    juce::Button& saveButton() noexcept { return saveButton_; }
    juce::Button& saveAsButton() noexcept { return saveAsButton_; }
    juce::Button& renameButton() noexcept { return renameButton_; }
    juce::Button& deleteButton() noexcept { return deleteButton_; }
    juce::TextEditor& searchBox() noexcept { return search_; }

    std::function<void()> onPresetLoaded;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    // ListBoxModel
    int getNumRows() override { return static_cast<int>(rows_.size()); }
    void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override { rowDoubleClicked(row); }
    void selectedRowsChanged(int) override { updateButtons(); }
    void returnKeyPressed(int row) override { loadRow(row); }

    void layoutContent() override;
    void applyFilter();
    void updateButtons();
    int selectedPreset() const; // preset index of the selected row, or -1

    PresetManager& presets_;
    PresetDialogs& dialogs_;
    juce::String category_ { "All" }, searchText_;
    std::vector<int> rows_;
    std::vector<std::unique_ptr<juce::TextButton>> chips_;
    juce::TextEditor search_;
    juce::ListBox list_;
    juce::TextButton saveButton_ { "SAVE" }, saveAsButton_ { "SAVE AS" }, renameButton_ { "RENAME" }, deleteButton_ { "DELETE" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PatchBrowser)
};
} // namespace racso
