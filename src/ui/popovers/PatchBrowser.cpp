#include "ui/popovers/PatchBrowser.h"

#include "plugin/Patch.h"
#include "plugin/PresetManager.h"
#include "ui/Theme.h"
#include "ui/popovers/PresetDialogs.h"

namespace racso
{
namespace
{
constexpr int kToolbarH = 26, kButtonH = 24, kSearchW = 190, kGap = 10;
const juce::Colour kAccent = theme::lcdText; // the browser belongs to the LCD

juce::String lowerTitle(const juce::String& s) { return s == "FX" ? s : s.toUpperCase(); }
} // namespace

PatchBrowser::PatchBrowser(PresetManager& presets, PresetDialogs& dialogs)
    : OverlayCard("PRESETS", kAccent), presets_(presets), dialogs_(dialogs)
{
    for (const auto& c : categories())
    {
        auto chip = std::make_unique<juce::TextButton>(lowerTitle(c));
        styleButton(*chip, kAccent);
        chip->setClickingTogglesState(false);
        chip->setRadioGroupId(1601);
        chip->onClick = [this, c] { setCategory(c); };
        addAndMakeVisible(*chip);
        chips_.push_back(std::move(chip));
    }

    search_.setTextToShowWhenEmpty("Search", theme::textDim.withAlpha(0.7f));
    search_.setFont(theme::ui(13.0f));
    search_.setIndents(8, 4);
    search_.setSelectAllWhenFocused(true);
    search_.onTextChange = [this] { setSearch(search_.getText()); };
    search_.onReturnKey = [this]
    {
        if (!rows_.empty())
            loadRow(list_.getSelectedRow() >= 0 ? list_.getSelectedRow() : 0);
    };
    search_.onEscapeKey = [this] { close(); };
    addAndMakeVisible(search_);

    list_.setModel(this);
    list_.setRowHeight(kRowH);
    list_.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff0e0e0e));
    list_.setColour(juce::ListBox::outlineColourId, theme::buttonEdge);
    list_.setOutlineThickness(1);
    list_.getViewport()->setScrollBarThickness(9);
    addAndMakeVisible(list_);

    for (auto* b : { &saveButton_, &saveAsButton_, &renameButton_, &deleteButton_ })
    {
        styleButton(*b, kAccent);
        addAndMakeVisible(*b);
    }
    saveButton_.onClick = [this] { dialogs_.saveCurrent(); };
    saveAsButton_.onClick = [this] { dialogs_.saveAs(); };
    renameButton_.onClick = [this]
    {
        if (const int p = selectedPreset(); p >= 0)
            dialogs_.rename(p);
    };
    deleteButton_.onClick = [this]
    {
        if (const int p = selectedPreset(); p >= 0)
            dialogs_.confirmDelete(p);
    };

    setSize(kPrefW, kPrefH);
    setCategory("All");
    // Start on the current preset.
    const int current = presets_.current();
    for (size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i] == current)
        {
            list_.selectRow(static_cast<int>(i));
            break;
        }
}

PatchBrowser::~PatchBrowser() { list_.setModel(nullptr); }

juce::StringArray PatchBrowser::categories() const
{
    juce::StringArray c { "All" };
    c.addArray(patchCategories());
    return c;
}

void PatchBrowser::setCategory(const juce::String& category)
{
    category_ = categories().contains(category) ? category : juce::String("All");
    const int index = categories().indexOf(category_);
    for (size_t i = 0; i < chips_.size(); ++i)
        chips_[i]->setToggleState(static_cast<int>(i) == index, juce::dontSendNotification);
    applyFilter();
}

void PatchBrowser::setSearch(const juce::String& text)
{
    searchText_ = text;
    if (search_.getText() != text)
        search_.setText(text, false);
    applyFilter();
}

void PatchBrowser::refresh() { applyFilter(); }

void PatchBrowser::applyFilter()
{
    const int keep = selectedPreset();
    rows_ = presets_.filter(category_, searchText_);
    list_.updateContent();
    list_.deselectAllRows();
    for (size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i] == keep)
            list_.selectRow(static_cast<int>(i));
    list_.repaint();
    updateButtons();
    repaint();
}

int PatchBrowser::selectedPreset() const
{
    const int row = list_.getSelectedRow();
    return row >= 0 && row < static_cast<int>(rows_.size()) ? rows_[static_cast<size_t>(row)] : -1;
}

void PatchBrowser::updateButtons()
{
    const int p = selectedPreset();
    const bool user = p >= 0 && p < presets_.size() && !presets_.at(p).factory;
    renameButton_.setEnabled(user);
    deleteButton_.setEnabled(user);
}

juce::String PatchBrowser::rowText(int row) const
{
    return row >= 0 && row < static_cast<int>(rows_.size()) ? presets_.at(rows_[static_cast<size_t>(row)]).name : juce::String();
}

juce::String PatchBrowser::rowBadge(int row) const
{
    if (row < 0 || row >= static_cast<int>(rows_.size()))
        return {};
    return presets_.at(rows_[static_cast<size_t>(row)]).factory ? "FACTORY" : "USER";
}

void PatchBrowser::selectRow(int row)
{
    list_.selectRow(row);
    updateButtons();
}

void PatchBrowser::rowDoubleClicked(int row) { loadRow(row); }

void PatchBrowser::loadRow(int row)
{
    if (row < 0 || row >= static_cast<int>(rows_.size()))
        return;
    if (presets_.load(rows_[static_cast<size_t>(row)]))
    {
        list_.selectRow(row);
        list_.repaint();
        if (onPresetLoaded)
            onPresetLoaded();
    }
}

bool PatchBrowser::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::returnKey && list_.getSelectedRow() >= 0)
    {
        loadRow(list_.getSelectedRow());
        return true;
    }
    return OverlayCard::keyPressed(key); // Escape closes
}

void PatchBrowser::layoutContent()
{
    auto c = content();
    auto toolbar = c.removeFromTop(kToolbarH);
    search_.setBounds(toolbar.removeFromRight(kSearchW));
    toolbar.removeFromRight(kGap);
    const int n = static_cast<int>(chips_.size());
    const int chipW = juce::jmin(58, (toolbar.getWidth() - (n - 1) * 4) / n);
    for (int i = 0; i < n; ++i)
        chips_[static_cast<size_t>(i)]->setBounds(toolbar.getX() + i * (chipW + 4), toolbar.getY() + 1, chipW, kToolbarH - 2);

    c.removeFromTop(kGap);
    auto buttons = c.removeFromBottom(kButtonH);
    c.removeFromBottom(kGap);
    list_.setBounds(c);

    constexpr int bw = 92;
    deleteButton_.setBounds(buttons.removeFromRight(bw));
    buttons.removeFromRight(6);
    renameButton_.setBounds(buttons.removeFromRight(bw));
    saveButton_.setBounds(buttons.removeFromLeft(bw));
    buttons.removeFromLeft(6);
    saveAsButton_.setBounds(buttons.removeFromLeft(bw));
}

void PatchBrowser::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= static_cast<int>(rows_.size()))
        return;
    const int index = rows_[static_cast<size_t>(row)];
    const auto& info = presets_.at(index);
    const bool current = index == presets_.current();
    const auto r = juce::Rectangle<int>(0, 0, width, height);

    if (selected)
    {
        g.setColour(kAccent.withAlpha(0.14f));
        g.fillRect(r);
    }
    else if (row % 2 == 1)
    {
        g.setColour(juce::Colours::white.withAlpha(0.02f));
        g.fillRect(r);
    }
    if (current) // marker bar for the loaded preset
    {
        g.setColour(kAccent);
        g.fillRect(r.withWidth(3).reduced(0, 4));
    }

    auto area = r.reduced(12, 0);
    // Badge (right).
    const bool factory = info.factory;
    const auto badgeText = factory ? juce::String("FACTORY") : juce::String("USER");
    const auto badgeColour = factory ? theme::osc : theme::fx;
    const auto badge = area.removeFromRight(64).withSizeKeepingCentre(64, 16).toFloat();
    g.setColour(badgeColour.withAlpha(0.14f));
    g.fillRoundedRectangle(badge, 8.0f);
    g.setColour(badgeColour.withAlpha(0.7f));
    g.drawRoundedRectangle(badge.reduced(0.5f), 8.0f, 1.0f);
    g.setFont(theme::ui(10.0f).withExtraKerningFactor(0.1f));
    g.drawText(badgeText, badge, juce::Justification::centred, false);
    area.removeFromRight(12);

    // Category column, then the name.
    g.setFont(theme::ui(12.0f));
    g.setColour(theme::textDim);
    g.drawText(lowerTitle(info.category), area.removeFromRight(70), juce::Justification::centredLeft, false);
    g.setFont(theme::ui(14.0f));
    g.setColour(current ? kAccent : theme::textMain);
    g.drawText(info.name, area, juce::Justification::centredLeft, true);
}

void PatchBrowser::paint(juce::Graphics& g)
{
    OverlayCard::paint(g);
    // Count / hint line just above the buttons.
    const auto c = content();
    g.setFont(theme::ui(11.5f));
    g.setColour(theme::textDim);
    const auto text = juce::String(static_cast<int>(rows_.size())) + (rows_.size() == 1 ? " preset" : " presets")
                      + juce::String::fromUTF8("  \xc2\xb7  double-click to load");
    g.drawText(text, saveAsButton_.getRight() + 12, c.getBottom() - kButtonH, renameButton_.getX() - saveAsButton_.getRight() - 24,
               kButtonH, juce::Justification::centred, true);
}

void PatchBrowser::paintOverChildren(juce::Graphics& g)
{
    if (!rows_.empty())
        return;
    g.setFont(theme::ui(13.0f));
    g.setColour(theme::textDim.withAlpha(0.8f));
    g.drawText("No presets match", list_.getBounds(), juce::Justification::centred, false);
}
} // namespace racso
