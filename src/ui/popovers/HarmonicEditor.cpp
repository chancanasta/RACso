#include "ui/popovers/HarmonicEditor.h"

#include <algorithm>
#include <cmath>

#include "dsp/Choices.h"
#include "dsp/Params.h"
#include "plugin/PluginProcessor.h"
#include "ui/RacsoLookAndFeel.h"
#include "ui/Theme.h"

namespace racso
{
namespace
{
// Layout (reference pixels inside the kPrefW x kPrefH card).
constexpr int kPadX = 14;
constexpr int kTitleH = 24;
constexpr int kRowY = 34, kRowH = 20;
constexpr int kBarsY = 64, kBarsH = 176, kBarPitch = 12;
constexpr int kNumbersH = 14;
constexpr int kPreviewW = 174, kPreviewH = 120;
constexpr int kButtonH = 22;
constexpr int kPresetsY = 282;

HarmonicEditor::Row normalised(HarmonicEditor::Row r)
{
    const float peak = *std::max_element(r.begin(), r.end());
    if (peak > 0.0f)
        for (auto& v : r)
            v /= peak;
    return r;
}

void styleButton(juce::TextButton& b, bool accentText = false)
{
    b.setColour(juce::TextButton::buttonColourId, theme::buttonBg);
    b.setColour(juce::TextButton::buttonOnColourId, theme::osc.withMultipliedSaturation(0.8f).darker(0.9f));
    b.setColour(juce::TextButton::textColourOffId, accentText ? theme::osc : theme::textMain);
    b.setColour(juce::TextButton::textColourOnId, theme::osc.brighter(0.4f));
}
} // namespace

// ---------------------------------------------------------------------------------------------
// Presets: original additive recipes (peak-normalised).

HarmonicEditor::Row HarmonicEditor::presetRecipe(Preset preset)
{
    Row r {};
    switch (preset)
    {
        case Preset::Saw: // every harmonic at ~1/n, tilted slightly darker towards the top
            for (int n = 1; n <= kCustomHarmonics; ++n)
                r[static_cast<size_t>(n - 1)] = (1.0f - 0.35f * static_cast<float>(n - 1) / (kCustomHarmonics - 1)) / static_cast<float>(n);
            break;
        case Preset::Square: // odd harmonics at 1/n, with faint evens for a little body
            for (int n = 1; n <= kCustomHarmonics; ++n)
                r[static_cast<size_t>(n - 1)] = (n % 2 == 1 ? 1.0f : 0.06f) / static_cast<float>(n);
            break;
        case Preset::Organ: // a drawbar-like registration: octave above the fundamental leads
        {
            const std::pair<int, float> stops[] = { { 1, 0.85f }, { 2, 1.0f }, { 3, 0.62f }, { 4, 0.7f },
                                                    { 6, 0.42f }, { 8, 0.36f }, { 10, 0.16f }, { 16, 0.12f } };
            for (const auto& [n, a] : stops)
                r[static_cast<size_t>(n - 1)] = a;
            break;
        }
        case Preset::Bell: // sparse, mostly odd, with strong upper partials
        {
            const std::pair<int, float> partials[] = { { 1, 1.0f },   { 3, 0.42f },  { 5, 0.14f },  { 7, 0.62f }, { 9, 0.2f },
                                                       { 11, 0.36f }, { 13, 0.26f }, { 17, 0.18f }, { 23, 0.12f }, { 29, 0.08f } };
            for (const auto& [n, a] : partials)
                r[static_cast<size_t>(n - 1)] = a;
            break;
        }
        case Preset::Hollow: // odd harmonics falling fast, third pulled back
            for (int n = 1; n <= kCustomHarmonics; n += 2)
                r[static_cast<size_t>(n - 1)] = (n == 3 ? 0.35f : 1.0f) / std::pow(static_cast<float>(n), 1.5f);
            break;
        case Preset::Sine:
        case Preset::Count:
        default: r[0] = 1.0f; break;
    }
    return normalised(r);
}

juce::String HarmonicEditor::presetName(Preset preset)
{
    switch (preset)
    {
        case Preset::Saw: return "SAW-ISH";
        case Preset::Square: return "SQUARE-ISH";
        case Preset::Organ: return "ORGAN";
        case Preset::Bell: return "BELL";
        case Preset::Hollow: return "HOLLOW";
        case Preset::Sine:
        case Preset::Count:
        default: return "SINE";
    }
}

// ---------------------------------------------------------------------------------------------

HarmonicEditor::HarmonicEditor(RacsoProcessor& proc, int oscIndex) : proc_(proc), osc_(oscIndex)
{
    setTitle("Harmonic editor");
    setWantsKeyboardFocus(true);

    for (int s = 0; s < kNumCustomWaves; ++s)
    {
        auto& b = slotButtons_[static_cast<size_t>(s)];
        b = std::make_unique<juce::TextButton>(juce::String(s + 1));
        styleButton(*b);
        b->setClickingTogglesState(false);
        b->setTooltip("Edit custom wave " + juce::String(s + 1));
        b->onClick = [this, s] { setSlot(s); };
        addAndMakeVisible(*b);
    }
    for (int p = 0; p < static_cast<int>(Preset::Count); ++p)
    {
        auto& b = presetButtons_[static_cast<size_t>(p)];
        b = std::make_unique<juce::TextButton>(presetName(static_cast<Preset>(p)));
        styleButton(*b);
        b->onClick = [this, p] { applyPreset(static_cast<Preset>(p)); };
        addAndMakeVisible(*b);
    }
    for (auto* b : { &copyButton_, &pasteButton_, &clearButton_ })
    {
        styleButton(*b);
        addAndMakeVisible(*b);
    }
    styleButton(closeButton_, true);
    addAndMakeVisible(closeButton_);
    copyButton_.onClick = [this] { copy(); };
    pasteButton_.onClick = [this] { paste(); };
    clearButton_.onClick = [this] { clear(); };
    closeButton_.onClick = [this] { close(); };
    pasteButton_.setEnabled(clipboard_.has_value());

    // Open on the slot the oscillator plays (slot 1 for a basic wave).
    int startSlot = 0;
    if (const auto* wave = proc_.apvts.getRawParameterValue(oscIndex == 2 ? pid::osc2Wave : pid::osc1Wave))
    {
        const int w = juce::roundToInt(wave->load()) - static_cast<int>(Waveform::Custom1);
        if (w >= 0 && w < kNumCustomWaves)
            startSlot = w;
    }
    slot_ = startSlot;
    bars_ = proc_.editableCustomHarmonics()[static_cast<size_t>(slot_)];
    updateSlotButtons();
    rebuildPreview();

    setSize(kPrefW, kPrefH);
    startTimerHz(10);
}

HarmonicEditor::~HarmonicEditor() { stopTimer(); }

void HarmonicEditor::setSlot(int slot)
{
    slot_ = juce::jlimit(0, kNumCustomWaves - 1, slot);
    drawing_ = false;
    setBars(proc_.editableCustomHarmonics()[static_cast<size_t>(slot_)], false);
    updateSlotButtons();
    repaint();
}

void HarmonicEditor::updateSlotButtons()
{
    for (int s = 0; s < kNumCustomWaves; ++s)
        slotButtons_[static_cast<size_t>(s)]->setToggleState(s == slot_, juce::dontSendNotification);
}

void HarmonicEditor::setBars(const Row& bars, bool send)
{
    bars_ = bars;
    if (send)
        proc_.setCustomHarmonics(slot_, bars_);
    rebuildPreview();
    repaint();
}

void HarmonicEditor::applyPreset(Preset preset) { setBars(presetRecipe(preset), true); }

void HarmonicEditor::copy()
{
    clipboard_ = bars_;
    pasteButton_.setEnabled(true);
}

void HarmonicEditor::paste()
{
    if (clipboard_)
        setBars(*clipboard_, true);
}

void HarmonicEditor::clear() { setBars(Row {}, true); }

void HarmonicEditor::close()
{
    stopTimer();
    if (onClose)
        onClose(); // may delete this: nothing after this line
}

void HarmonicEditor::timerCallback()
{
    // Follow recipe changes made elsewhere (patch loads, the other oscillator's editor).
    if (drawing_)
        return;
    const auto current = proc_.editableCustomHarmonics()[static_cast<size_t>(slot_)];
    if (current != bars_)
        setBars(current, false);
    pasteButton_.setEnabled(clipboard_.has_value());
}

// ---------------------------------------------------------------------------------------------
// Drawing

juce::Rectangle<int> HarmonicEditor::barBounds(int index) const
{
    return { barsArea_.getX() + index * kBarPitch, barsArea_.getY(), kBarPitch, barsArea_.getHeight() };
}

int HarmonicEditor::barAt(float x) const
{
    return juce::jlimit(0, kCustomHarmonics - 1, static_cast<int>(std::floor((x - static_cast<float>(barsArea_.getX())) / kBarPitch)));
}

float HarmonicEditor::valueAt(float y) const
{
    const float v = 1.0f - (y - static_cast<float>(barsArea_.getY())) / static_cast<float>(juce::jmax(1, barsArea_.getHeight()));
    return juce::jlimit(0.0f, 1.0f, v);
}

void HarmonicEditor::drawTo(juce::Point<float> p)
{
    const int bar = barAt(p.x);
    const float value = valueAt(p.y);
    Row next = bars_;
    if (lastBar_ < 0 || lastBar_ == bar)
    {
        next[static_cast<size_t>(bar)] = value;
    }
    else
    {
        // Fill every bar passed over since the last event along a straight line.
        const int step = bar > lastBar_ ? 1 : -1;
        const int span = std::abs(bar - lastBar_);
        for (int i = 1; i <= span; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(span);
            next[static_cast<size_t>(lastBar_ + i * step)] = lastValue_ + (value - lastValue_) * t;
        }
    }
    lastBar_ = bar;
    lastValue_ = value;
    hoverBar_ = bar;
    if (next != bars_)
        setBars(next, true);
}

void HarmonicEditor::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || !barsArea_.toFloat().expanded(0.0f, 4.0f).contains(e.position))
        return;
    drawing_ = true;
    lastBar_ = -1;
    drawTo(e.position);
}

void HarmonicEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (drawing_)
        drawTo(e.position);
}

void HarmonicEditor::mouseUp(const juce::MouseEvent&)
{
    drawing_ = false;
    lastBar_ = -1;
}

void HarmonicEditor::mouseMove(const juce::MouseEvent& e)
{
    const int bar = barsArea_.toFloat().contains(e.position) ? barAt(e.position.x) : -1;
    if (bar != hoverBar_)
    {
        hoverBar_ = bar;
        repaint(barsArea_.getUnion(juce::Rectangle<int>(kPadX, kRowY, barsArea_.getWidth(), kRowH)).expanded(2));
    }
}

void HarmonicEditor::mouseExit(const juce::MouseEvent&)
{
    if (!drawing_ && hoverBar_ >= 0)
    {
        hoverBar_ = -1;
        repaint();
    }
}

bool HarmonicEditor::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// Preview: one cycle of the slot, peak-normalised like the bank's tables (silent if all zero).

void HarmonicEditor::rebuildPreview()
{
    float peak = 0.0f;
    for (int i = 0; i < kPreviewPoints; ++i)
    {
        const double t = static_cast<double>(i) / kPreviewPoints;
        double v = 0.0;
        for (int n = 1; n <= kCustomHarmonics; ++n)
            if (const float a = bars_[static_cast<size_t>(n - 1)]; a != 0.0f)
                v += a * std::sin(juce::MathConstants<double>::twoPi * n * t);
        preview_[static_cast<size_t>(i)] = static_cast<float>(v);
        peak = juce::jmax(peak, std::abs(static_cast<float>(v)));
    }
    for (auto& v : preview_)
        v = peak > 1.0e-6f ? v / peak : 0.0f;

    previewPath_.clear();
    const auto area = previewArea_.toFloat().reduced(8.0f, 10.0f);
    if (area.isEmpty())
        return;
    for (int i = 0; i <= kPreviewPoints; ++i)
    {
        const float x = area.getX() + area.getWidth() * static_cast<float>(i) / kPreviewPoints;
        const float y = area.getCentreY() - preview_[static_cast<size_t>(i % kPreviewPoints)] * area.getHeight() * 0.5f;
        if (i == 0)
            previewPath_.startNewSubPath(x, y);
        else
            previewPath_.lineTo(x, y);
    }
}

// ---------------------------------------------------------------------------------------------
// Layout and painting

void HarmonicEditor::resized()
{
    const int w = getWidth();
    closeButton_.setBounds(w - kPadX - 60, 5, 60, 17);

    for (int s = 0; s < kNumCustomWaves; ++s)
        slotButtons_[static_cast<size_t>(s)]->setBounds(kPadX + 40 + s * 28, kRowY, 24, kRowH);

    barsArea_ = { kPadX, kBarsY, kBarPitch * kCustomHarmonics, kBarsH };
    previewArea_ = { w - kPadX - kPreviewW, kBarsY, kPreviewW, kPreviewH };

    const int third = (kPreviewW - 8) / 3;
    int x = previewArea_.getX();
    for (auto* b : { &copyButton_, &pasteButton_, &clearButton_ })
    {
        b->setBounds(x, previewArea_.getBottom() + 12, third, kButtonH);
        x += third + 4;
    }

    const int presetsX = kPadX + 52;
    const int presetW = (w - kPadX - presetsX - 5 * 6) / static_cast<int>(Preset::Count);
    for (int p = 0; p < static_cast<int>(Preset::Count); ++p)
        presetButtons_[static_cast<size_t>(p)]->setBounds(presetsX + p * (presetW + 6), kPresetsY, presetW, kButtonH + 2);

    rebuildPreview();
}

void HarmonicEditor::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();

    const auto title = juce::String("HARMONICS  ") + juce::String::charToString(static_cast<juce::juce_wchar>(0x00B7)) + "  OSC "
                       + juce::String(osc_);
    RacsoLookAndFeel::drawSectionFrame(g, b, title,
                                       theme::osc, static_cast<float>(closeButton_.getX() - 10));

    g.setFont(theme::ui(11.0f).withExtraKerningFactor(0.12f));
    g.setColour(theme::textDim);
    g.drawText("SLOT", kPadX, kRowY, 36, kRowH, juce::Justification::centredLeft, false);
    g.drawText("SHAPES", kPadX, kPresetsY, 50, kButtonH + 2, juce::Justification::centredLeft, false);
    g.drawText("SLOT " + juce::String(slot_ + 1) + " PREVIEW", previewArea_.getX(), kRowY, kPreviewW, kRowH,
               juce::Justification::centredLeft, false);

    // Readout of the bar under the mouse (or being drawn).
    if (hoverBar_ >= 0)
    {
        g.setFont(theme::ui(12.0f));
        g.setColour(theme::osc.brighter(0.3f));
        g.drawText("H" + juce::String(hoverBar_ + 1) + "   " + juce::String(juce::roundToInt(bars_[static_cast<size_t>(hoverBar_)] * 100.0f)) + "%",
                   barsArea_.getRight() - 110, kRowY, 110, kRowH, juce::Justification::centredRight, false);
    }

    paintBars(g);
    paintPreview(g);

    g.setFont(theme::ui(11.0f));
    g.setColour(theme::textDim.withAlpha(0.8f));
    g.drawText("Changes play immediately", previewArea_.getX(), copyButton_.getBottom() + 8, kPreviewW, 16,
               juce::Justification::centred, false);

    // Rule above the shapes row.
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.fillRect(juce::Rectangle<float>(static_cast<float>(kPadX), static_cast<float>(kPresetsY - 12), b.getWidth() - 2.0f * kPadX, 1.0f));
}

void HarmonicEditor::paintBars(juce::Graphics& g) const
{
    const auto area = barsArea_.toFloat();
    const auto well = area.expanded(3.0f, 3.0f);
    g.setColour(juce::Colour(0xff0b0b0b));
    g.fillRoundedRectangle(well, 4.0f);
    g.setColour(juce::Colour(0xff050505));
    g.drawRoundedRectangle(well.reduced(0.5f), 4.0f, 1.0f);

    // Grid: quarter lines, and a slightly brighter line every 8 harmonics.
    g.setColour(juce::Colours::white.withAlpha(0.05f));
    for (int q = 1; q < 4; ++q)
        g.fillRect(juce::Rectangle<float>(area.getX(), area.getY() + area.getHeight() * static_cast<float>(q) / 4.0f, area.getWidth(), 1.0f));
    g.setColour(juce::Colours::white.withAlpha(0.07f));
    for (int c = 8; c < kCustomHarmonics; c += 8)
        g.fillRect(juce::Rectangle<float>(area.getX() + static_cast<float>(c * kBarPitch) - 0.5f, area.getY(), 1.0f, area.getHeight()));

    for (int i = 0; i < kCustomHarmonics; ++i)
    {
        const auto col = barBounds(i).toFloat();
        if (i == hoverBar_)
        {
            g.setColour(theme::osc.withAlpha(0.08f));
            g.fillRect(col);
        }
        const float v = bars_[static_cast<size_t>(i)];
        if (v <= 0.0f)
        {
            g.setColour(theme::osc.withAlpha(0.22f));
            g.fillRect(juce::Rectangle<float>(col.getX() + 2.0f, area.getBottom() - 1.0f, col.getWidth() - 4.0f, 1.0f));
            continue;
        }
        const float h = juce::jmax(1.0f, v * area.getHeight());
        const juce::Rectangle<float> bar(col.getX() + 2.0f, area.getBottom() - h, col.getWidth() - 4.0f, h);
        juce::ColourGradient fill(theme::osc.withAlpha(0.95f), 0.0f, area.getY(), theme::osc.darker(0.9f).withAlpha(0.9f), 0.0f,
                                  area.getBottom(), false);
        g.setGradientFill(fill);
        g.fillRect(bar);
        g.setColour(theme::osc.brighter(0.5f));
        g.fillRect(bar.withHeight(juce::jmin(2.0f, h)));
    }

    // Harmonic numbers under the bars.
    g.setFont(theme::ui(10.0f));
    g.setColour(theme::textDim);
    for (const int n : { 1, 4, 8, 12, 16, 20, 24, 28, 32 })
    {
        const auto col = barBounds(n - 1);
        g.drawText(juce::String(n), col.getCentreX() - 12, barsArea_.getBottom() + 5, 24, kNumbersH, juce::Justification::centred, false);
    }
}

void HarmonicEditor::paintPreview(juce::Graphics& g) const
{
    const auto b = previewArea_.toFloat();
    g.setColour(juce::Colour(0xff060606));
    g.fillRoundedRectangle(b, 4.0f);
    const auto glass = b.reduced(1.5f);
    juce::ColourGradient bg(theme::lcdBg.brighter(0.05f), 0.0f, glass.getY(), theme::lcdBg.darker(0.35f), 0.0f, glass.getBottom(), false);
    g.setGradientFill(bg);
    g.fillRoundedRectangle(glass, 3.0f);

    g.setColour(theme::lcdText.withAlpha(0.12f));
    g.fillRect(juce::Rectangle<float>(glass.getX() + 4.0f, glass.getCentreY(), glass.getWidth() - 8.0f, 1.0f));
    for (int q = 1; q < 4; ++q)
        g.fillRect(juce::Rectangle<float>(glass.getX() + glass.getWidth() * static_cast<float>(q) / 4.0f, glass.getY() + 4.0f, 1.0f,
                                          glass.getHeight() - 8.0f));

    g.setColour(theme::lcdText.withAlpha(0.25f));
    g.strokePath(previewPath_, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(theme::lcdText);
    g.strokePath(previewPath_, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace racso
