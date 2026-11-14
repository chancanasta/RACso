#include "ui/sections/HeaderBar.h"

#include "ui/Theme.h"

namespace racso
{
// Dark rounded key with a text caption or a vector arrow.
class HeaderBar::HeaderButton final : public juce::Button
{
public:
    enum class Glyph { Text, Prev, Next };

    HeaderButton(const juce::String& name, Glyph glyph) : juce::Button(name), glyph_(glyph)
    {
        setButtonText(name);
        setTitle(name);
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        auto& lnf = getLookAndFeel();
        lnf.drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId), highlighted, down);

        const auto b = getLocalBounds().toFloat().translated(0.0f, down ? 1.0f : 0.0f);
        g.setColour(theme::textMain);
        if (glyph_ == Glyph::Text)
        {
            g.setFont(theme::ui(13.0f).withExtraKerningFactor(0.1f));
            g.drawText(getButtonText(), b, juce::Justification::centred, false);
            return;
        }

        const auto c = b.getCentre();
        const float s = b.getHeight() * 0.2f;
        juce::Path tri;
        if (glyph_ == Glyph::Prev)
            tri.addTriangle(c.x - s, c.y, c.x + s * 0.8f, c.y - s, c.x + s * 0.8f, c.y + s);
        else
            tri.addTriangle(c.x + s, c.y, c.x - s * 0.8f, c.y - s, c.x - s * 0.8f, c.y + s);
        g.fillPath(tri);
    }

private:
    Glyph glyph_;
};

HeaderBar::HeaderBar(PresetManager& presets)
    : presets_(presets),
      prev_(std::make_unique<HeaderButton>("Previous", HeaderButton::Glyph::Prev)),
      next_(std::make_unique<HeaderButton>("Next", HeaderButton::Glyph::Next)),
      save_(std::make_unique<HeaderButton>("SAVE", HeaderButton::Glyph::Text)),
      menu_(std::make_unique<HeaderButton>("MENU", HeaderButton::Glyph::Text))
{
    for (auto* c : std::initializer_list<juce::Component*> { &lcd_, prev_.get(), next_.get(), save_.get(), menu_.get() })
        addAndMakeVisible(c);

    prev_->onClick = [this]
    {
        presets_.previous();
        refreshPatch(true);
    };
    next_->onClick = [this]
    {
        presets_.next();
        refreshPatch(true);
    };
    save_->onClick = [this]
    {
        if (onSave)
            onSave();
    };
    menu_->onClick = [this]
    {
        if (onMenu)
            onMenu();
    };
    lcd_.onClick = [this]
    {
        if (onLcdClicked)
            onLcdClicked();
    };
    lcd_.setMouseCursor(juce::MouseCursor::PointingHandCursor);

    refreshPatch(true);
    startTimerHz(10);
}

HeaderBar::~HeaderBar() { stopTimer(); }

juce::Button& HeaderBar::prevButton() noexcept { return *prev_; }
juce::Button& HeaderBar::nextButton() noexcept { return *next_; }
juce::Button& HeaderBar::saveButton() noexcept { return *save_; }
juce::Button& HeaderBar::menuButton() noexcept { return *menu_; }

void HeaderBar::refreshPatch(bool force)
{
    const int index = presets_.current();
    const auto name = presets_.currentName();
    const auto category = presets_.currentCategory();
    if (!force && index == shownIndex_ && name == shownName_ && category == shownCategory_)
        return;
    shownIndex_ = index;
    shownName_ = name;
    shownCategory_ = category;
    lcd_.showPatch(name, index, category);
    if (force)
        lcd_.revertNow(); // a preset step shows the patch at once, even right after a knob touch
}

void HeaderBar::resized()
{
    const auto h = getLocalBounds();
    lcd_.setBounds(static_cast<int>(kWordmarkW) + 14, 5, 340, h.getHeight() - 10);

    constexpr int bh = 28, gapX = 6;
    const int by = h.getCentreY() - bh / 2;
    int x = h.getRight();
    for (auto [button, w] : { std::pair { menu_.get(), 68 }, std::pair { save_.get(), 64 }, std::pair { next_.get(), 34 },
                              std::pair { prev_.get(), 34 } })
    {
        x -= w;
        button->setBounds(x, by, w, bh);
        x -= gapX;
    }
}

void HeaderBar::paint(juce::Graphics& g)
{
    const auto h = getLocalBounds().toFloat();

    // Wordmark: Righteous, brushed-silver fill over a soft shadow.
    const auto font = theme::wordmark(44.0f);
    const auto area = h.withWidth(kWordmarkW).withTrimmedLeft(2.0f);
    g.setFont(font);
    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.drawText("RACso", area.translated(1.0f, 2.0f), juce::Justification::centredLeft, false);
    juce::ColourGradient silver(juce::Colour(0xfff2f3f5), 0.0f, area.getY() + 8.0f, juce::Colour(0xff9ba1a8), 0.0f,
                                area.getBottom() - 8.0f, false);
    g.setGradientFill(silver);
    g.drawText("RACso", area, juce::Justification::centredLeft, false);

    // Caption between the LCD and the buttons.
    const float captionX = static_cast<float>(lcd_.getRight()) + 18.0f;
    const float captionR = static_cast<float>(prev_->getX()) - 18.0f;
    if (captionR > captionX)
    {
        g.setFont(theme::ui(11.0f).withExtraKerningFactor(0.25f));
        g.setColour(theme::textDim);
        g.drawText("POLYPHONIC SYNTHESIZER", juce::Rectangle<float>(captionX, 0.0f, captionR - captionX, h.getHeight()),
                   juce::Justification::centredRight, false);
    }
}
} // namespace racso
