#include "ui/RacsoLookAndFeel.h"

#include "ui/Theme.h"
#include "ui/widgets/Knob.h"

namespace racso
{
namespace
{
juce::Path arc(juce::Point<float> c, float r, float from, float to)
{
    juce::Path p;
    p.addCentredArc(c.x, c.y, r, r, 0.0f, from, to, true);
    return p;
}
} // namespace

RacsoLookAndFeel::RacsoLookAndFeel()
{
    setDefaultSansSerifTypeface(theme::uiTypeface());

    setColour(juce::ResizableWindow::backgroundColourId, theme::face);
    setColour(juce::TextButton::buttonColourId, theme::buttonBg);
    setColour(juce::TextButton::buttonOnColourId, theme::buttonBg.brighter(0.2f));
    setColour(juce::TextButton::textColourOffId, theme::textMain);
    setColour(juce::TextButton::textColourOnId, theme::textMain);
    setColour(juce::ComboBox::outlineColourId, theme::buttonEdge);
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff1a1a1a));
    setColour(juce::PopupMenu::textColourId, theme::textMain);
    setColour(juce::PopupMenu::headerTextColourId, theme::textDim);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xff2e3238));
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour(juce::TooltipWindow::backgroundColourId, juce::Colour(0xff1a1a1a));
    setColour(juce::TooltipWindow::textColourId, theme::textMain);
    setColour(juce::TooltipWindow::outlineColourId, theme::buttonEdge);

    // Combo boxes, text fields, lists and dialogs (Task 16 popovers).
    setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff101010));
    setColour(juce::ComboBox::textColourId, theme::textMain);
    setColour(juce::ComboBox::arrowColourId, theme::textDim);
    setColour(juce::ComboBox::focusedOutlineColourId, theme::buttonEdge.brighter(0.4f));
    setColour(juce::ComboBox::buttonColourId, theme::buttonBg);
    setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff101010));
    setColour(juce::TextEditor::textColourId, theme::textMain);
    setColour(juce::TextEditor::outlineColourId, theme::buttonEdge);
    setColour(juce::TextEditor::focusedOutlineColourId, theme::lcdText.withAlpha(0.6f));
    setColour(juce::TextEditor::highlightColourId, theme::lcdText.withAlpha(0.25f));
    setColour(juce::TextEditor::highlightedTextColourId, juce::Colours::white);
    setColour(juce::CaretComponent::caretColourId, theme::lcdText);
    setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff0e0e0e));
    setColour(juce::ListBox::textColourId, theme::textMain);
    setColour(juce::ScrollBar::thumbColourId, juce::Colour(0xff4a4d52));
    setColour(juce::AlertWindow::backgroundColourId, theme::sectionBg);
    setColour(juce::AlertWindow::textColourId, theme::textMain);
    setColour(juce::AlertWindow::outlineColourId, theme::buttonEdge);
    setColour(juce::Label::textColourId, theme::textMain);
}

juce::Font RacsoLookAndFeel::getComboBoxFont(juce::ComboBox& box)
{
    return theme::ui(juce::jlimit(11.0f, 14.0f, static_cast<float>(box.getHeight()) * 0.55f));
}

void RacsoLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto b = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)).reduced(0.5f);
    constexpr float corner = 3.0f;
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(b, corner);
    g.setColour(box.isMouseOver(true) ? theme::buttonEdge.brighter(0.3f) : theme::buttonEdge);
    g.drawRoundedRectangle(b, corner, 1.0f);

    // Small chevron on the right.
    const float cx = b.getRight() - 11.0f, cy = b.getCentreY();
    juce::Path chevron;
    chevron.startNewSubPath(cx - 3.5f, cy - 1.5f);
    chevron.lineTo(cx, cy + 2.0f);
    chevron.lineTo(cx + 3.5f, cy - 1.5f);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId).withAlpha(box.isEnabled() ? 1.0f : 0.4f));
    g.strokePath(chevron, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void RacsoLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(4, 1, box.getWidth() - 24, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

// ---------------------------------------------------------------------------------------------
// Knobs

juce::Slider::SliderLayout RacsoLookAndFeel::getSliderLayout(juce::Slider& slider)
{
    if (dynamic_cast<Knob*>(&slider) == nullptr)
        return LookAndFeel_V4::getSliderLayout(slider);

    // Square knob body on top, label strip below (drawn by Knob::paint).
    auto area = slider.getLocalBounds();
    area.removeFromBottom(Knob::kLabelHeight);
    const int side = juce::jmin(area.getWidth(), area.getHeight());
    juce::Slider::SliderLayout layout;
    layout.sliderBounds = area.withSizeKeepingCentre(side, side);
    return layout;
}

void RacsoLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                        float startAngle, float endAngle, juce::Slider& slider)
{
    const auto* knob = dynamic_cast<const Knob*>(&slider);
    const auto pointer = knob != nullptr ? knob->pointerColour() : slider.findColour(juce::Slider::rotarySliderFillColourId);
    const float mod = knob != nullptr ? knob->modulationAmount() : 0.0f;

    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(1.0f);
    const auto c = bounds.getCentre();
    const float r = bounds.getWidth() * 0.5f;
    const float trackR = r - 2.0f;
    const float trackW = juce::jmax(2.0f, r * 0.075f);
    const float capR = r * 0.70f;
    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const bool enabled = slider.isEnabled();

    // Track groove and value arc (from the bottom of the sweep, or from the top for bipolar ranges).
    g.setColour(juce::Colour(0xff080808));
    g.strokePath(arc(c, trackR, startAngle, endAngle), juce::PathStrokeType(trackW + 1.5f, juce::PathStrokeType::curved,
                                                                             juce::PathStrokeType::rounded));
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float origin = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs(angle - origin) > 1.0e-3f)
    {
        g.setColour(pointer.withAlpha(enabled ? 0.85f : 0.3f));
        g.strokePath(arc(c, trackR, juce::jmin(origin, angle), juce::jmax(origin, angle)),
                     juce::PathStrokeType(trackW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Drop shadow under the cap.
    {
        juce::ColourGradient shadow(juce::Colours::black.withAlpha(0.55f), c.x, c.y + capR * 0.15f,
                                    juce::Colours::transparentBlack, c.x, c.y + capR * 0.15f + capR * 1.25f, true);
        g.setGradientFill(shadow);
        g.fillEllipse(juce::Rectangle<float>(capR * 2.5f, capR * 2.5f).withCentre(c.translated(0.0f, capR * 0.15f)));
    }

    // Modulation ring: a light band just outside the cap from the value to value + depth.
    if (std::abs(mod) > 1.0e-4f)
    {
        const float span = endAngle - startAngle;
        const float modAngle = juce::jlimit(startAngle, endAngle, angle + mod * span);
        const float ringR = capR + (trackR - capR) * 0.45f;
        g.setColour(juce::Colours::white.withAlpha(0.75f));
        g.strokePath(arc(c, ringR, juce::jmin(angle, modAngle), juce::jmax(angle, modAngle)),
                     juce::PathStrokeType(juce::jmax(1.5f, r * 0.05f), juce::PathStrokeType::curved,
                                          juce::PathStrokeType::rounded));
    }

    // Skirt: darker brushed ring.
    const auto capBounds = juce::Rectangle<float>(capR * 2.0f, capR * 2.0f).withCentre(c);
    {
        juce::ColourGradient skirt(juce::Colour(0xffc9cdd2), c.x, c.y - capR, juce::Colour(0xff5d6268), c.x, c.y + capR, false);
        g.setGradientFill(skirt);
        g.fillEllipse(capBounds);
    }

    // Top face: radial silver with an off-centre highlight.
    const float faceR = capR * 0.84f;
    const auto faceBounds = juce::Rectangle<float>(faceR * 2.0f, faceR * 2.0f).withCentre(c);
    {
        juce::ColourGradient face(juce::Colour(0xfff4f5f7), c.x - faceR * 0.35f, c.y - faceR * 0.45f,
                                  juce::Colour(0xff8c9197), c.x + faceR * 0.6f, c.y + faceR * 0.9f, true);
        face.addColour(0.45, juce::Colour(0xffc4c8cd));
        g.setGradientFill(face);
        g.fillEllipse(faceBounds);
        g.setColour(juce::Colour(0xff4a4e53).withAlpha(0.8f));
        g.drawEllipse(faceBounds, juce::jmax(0.75f, r * 0.02f));
    }
    g.setColour(juce::Colour(0xff2a2d31));
    g.drawEllipse(capBounds, juce::jmax(1.0f, r * 0.025f));

    // Pointer: a coloured bar with a thin dark outline so it reads on the silver.
    {
        const float w = juce::jmax(2.0f, capR * 0.14f);
        const auto dir = juce::Point<float>(std::sin(angle), -std::cos(angle));
        const auto p0 = c + dir * (capR * 0.30f);
        const auto p1 = c + dir * (capR * 0.94f);
        juce::Path line;
        line.startNewSubPath(p0);
        line.lineTo(p1);
        g.setColour(juce::Colour(0xff1a1c1f));
        g.strokePath(line, juce::PathStrokeType(w + 1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(enabled ? pointer : pointer.withSaturation(0.2f));
        g.strokePath(line, juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

// ---------------------------------------------------------------------------------------------
// Buttons

void RacsoLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& background,
                                            bool highlighted, bool down)
{
    const auto b = button.getLocalBounds().toFloat().reduced(0.5f);
    const float corner = juce::jmin(5.0f, b.getHeight() * 0.25f);
    auto base = background;
    if (down)
        base = base.darker(0.3f);
    else if (highlighted)
        base = base.brighter(0.25f);

    juce::ColourGradient fill(base.brighter(0.12f), b.getX(), b.getY(), base.darker(0.25f), b.getX(), b.getBottom(), false);
    g.setGradientFill(fill);
    g.fillRoundedRectangle(b, corner);
    g.setColour(highlighted ? theme::buttonEdge.brighter(0.3f) : theme::buttonEdge);
    g.drawRoundedRectangle(b, corner, 1.0f);
}

juce::Font RacsoLookAndFeel::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return theme::ui(juce::jmin(14.0f, static_cast<float>(buttonHeight) * 0.5f)).withExtraKerningFactor(0.08f);
}

void RacsoLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool down)
{
    g.setFont(getTextButtonFont(button, button.getHeight()));
    g.setColour(button.findColour(button.getToggleState() ? juce::TextButton::textColourOnId
                                                          : juce::TextButton::textColourOffId)
                    .withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f));
    g.drawText(button.getButtonText(), button.getLocalBounds().translated(0, down ? 1 : 0),
               juce::Justification::centred, false);
}

juce::Font RacsoLookAndFeel::getPopupMenuFont() { return theme::ui(15.0f); }

// ---------------------------------------------------------------------------------------------
// Panel chrome

void RacsoLookAndFeel::drawSectionFrame(juce::Graphics& g, juce::Rectangle<float> b, const juce::String& title,
                                        juce::Colour accent, float ruleRight)
{
    constexpr float corner = 6.0f;
    constexpr float strip = 3.0f;

    // Body with a faint top-to-bottom sheen.
    juce::ColourGradient body(theme::sectionBg.brighter(0.06f), b.getX(), b.getY(), theme::sectionBg.darker(0.12f), b.getX(),
                              b.getBottom(), false);
    g.setGradientFill(body);
    g.fillRoundedRectangle(b, corner);
    g.setColour(theme::sectionEdge);
    g.drawRoundedRectangle(b.reduced(0.5f), corner, 1.0f);

    // Accent strip along the top edge (clipped to the rounded outline).
    {
        juce::Graphics::ScopedSaveState save(g);
        juce::Path outline;
        outline.addRoundedRectangle(b, corner);
        g.reduceClipRegion(outline);
        g.setColour(accent);
        g.fillRect(b.withHeight(strip));
        g.setColour(accent.withAlpha(0.10f));
        g.fillRect(b.withTrimmedTop(strip).withHeight(18.0f));
    }

    // Label in the accent colour, followed by a hairline rule to the right edge.
    if (title.isNotEmpty())
    {
        const auto font = theme::ui(13.0f).withExtraKerningFactor(0.12f);
        g.setFont(font);
        g.setColour(accent);
        const float textX = b.getX() + 10.0f;
        const float textY = b.getY() + strip + 2.0f;
        const float textW = juce::GlyphArrangement::getStringWidth(font, title);
        g.drawText(title, juce::Rectangle<float>(textX, textY, textW + 4.0f, 16.0f), juce::Justification::centredLeft, false);
        const float ruleX = textX + textW + 10.0f;
        const float ruleEnd = ruleRight >= 0.0f ? ruleRight : b.getRight() - 10.0f;
        if (ruleEnd > ruleX)
        {
            g.setColour(accent.withAlpha(0.35f));
            g.fillRect(juce::Rectangle<float>(ruleX, textY + 7.5f, ruleEnd - ruleX, 1.0f));
        }
    }
}

void RacsoLookAndFeel::drawCheek(juce::Graphics& g, juce::Rectangle<float> b, bool leftSide)
{
    // Moulded end panel: horizontal bevel (light edge facing out, shadow facing the face).
    const auto light = theme::cheekLight;
    const auto dark = theme::cheekDark;
    juce::ColourGradient bevel(leftSide ? light : dark, b.getX(), 0.0f, leftSide ? dark : light, b.getRight(), 0.0f, false);
    bevel.addColour(0.5, light.darker(0.35f));
    g.setGradientFill(bevel);
    g.fillRect(b);

    // Vertical sheen: a little lighter at the top.
    juce::ColourGradient sheen(juce::Colours::white.withAlpha(0.05f), 0.0f, b.getY(), juce::Colours::black.withAlpha(0.2f), 0.0f,
                               b.getBottom(), false);
    g.setGradientFill(sheen);
    g.fillRect(b);

    // Groove where the cheek meets the face.
    g.setColour(juce::Colours::black);
    g.fillRect(leftSide ? b.withX(b.getRight() - 1.5f).withWidth(1.5f) : b.withWidth(1.5f));

    // Two recessed screws.
    for (const float yy : { b.getY() + 26.0f, b.getBottom() - 26.0f })
    {
        const auto sc = juce::Point<float>(b.getCentreX(), yy);
        const float sr = juce::jmin(5.0f, b.getWidth() * 0.22f);
        juce::ColourGradient head(juce::Colour(0xff6c7076), sc.x - sr * 0.4f, sc.y - sr * 0.4f, juce::Colour(0xff222427), sc.x + sr,
                                  sc.y + sr, true);
        g.setGradientFill(head);
        g.fillEllipse(juce::Rectangle<float>(sr * 2.0f, sr * 2.0f).withCentre(sc));
        g.setColour(juce::Colours::black.withAlpha(0.8f));
        g.drawEllipse(juce::Rectangle<float>(sr * 2.0f, sr * 2.0f).withCentre(sc), 0.8f);
        juce::Path slot;
        slot.startNewSubPath(sc.translated(-sr * 0.6f, -sr * 0.25f));
        slot.lineTo(sc.translated(sr * 0.6f, sr * 0.25f));
        g.strokePath(slot, juce::PathStrokeType(1.2f));
    }
}
} // namespace racso
