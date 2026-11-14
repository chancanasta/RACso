#include "ui/sections/KeyboardStrip.h"

#include "plugin/PluginProcessor.h"
#include "ui/Theme.h"

namespace racso
{
namespace
{
constexpr int kOctaveButtonW = 16;
constexpr int kKeysShown = 12 * KeyboardStrip::kVisibleOctaves; // C .. B, five octaves
}

// Narrow key-height button with an arrow: shifts the keyboard by an octave.
class KeyboardStrip::OctaveButton final : public juce::Button
{
public:
    explicit OctaveButton(bool up) : juce::Button(up ? "Octave Up" : "Octave Down"), up_(up) { setTitle(getName()); }

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(juce::Colour(down ? 0xff111111u : (over ? 0xff292929u : 0xff1d1d1du)));
        g.fillRoundedRectangle(b, 3.0f);
        g.setColour(theme::buttonEdge);
        g.drawRoundedRectangle(b.reduced(0.5f), 3.0f, 1.0f);
        const auto c = b.getCentre();
        const float s = juce::jmin(4.5f, b.getWidth() * 0.28f);
        juce::Path tri;
        if (up_)
            tri.addTriangle(c.x + s, c.y, c.x - s * 0.8f, c.y - s, c.x - s * 0.8f, c.y + s);
        else
            tri.addTriangle(c.x - s, c.y, c.x + s * 0.8f, c.y - s, c.x + s * 0.8f, c.y + s);
        g.setColour(isEnabled() ? (over ? theme::textMain : theme::textDim) : theme::textDim.withAlpha(0.3f));
        g.fillPath(tri);
    }

private:
    bool up_;
};

// Keys with a little depth: ivory keys with a front lip, glossy black keys, the oscillator blue for
// pressed keys.
class KeyboardStrip::Keys final : public juce::MidiKeyboardComponent
{
public:
    explicit Keys(juce::MidiKeyboardState& state) : juce::MidiKeyboardComponent(state, horizontalKeyboard)
    {
        setColour(keySeparatorLineColourId, juce::Colour(0xff4a4a4a));
        setColour(mouseOverKeyOverlayColourId, juce::Colours::white.withAlpha(0.08f));
        setColour(keyDownOverlayColourId, theme::osc.withAlpha(0.6f));
        setColour(shadowColourId, juce::Colours::black.withAlpha(0.35f));
        setTitle("Keyboard");
    }

    void drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver, juce::Colour line,
                       juce::Colour) override
    {
        const auto key = area.reduced(0.5f, 0.0f);
        juce::ColourGradient body(juce::Colour(0xfff1f1ee), 0.0f, key.getY(), juce::Colour(0xffcdcdc8), 0.0f, key.getBottom(), false);
        g.setGradientFill(body);
        g.fillRect(key);
        if (isDown)
        {
            g.setColour(findColour(keyDownOverlayColourId));
            g.fillRect(key);
        }
        else if (isOver)
        {
            g.setColour(juce::Colours::black.withAlpha(0.06f));
            g.fillRect(key);
        }
        g.setColour(juce::Colours::black.withAlpha(0.18f)); // front lip
        g.fillRect(key.withTop(key.getBottom() - 3.0f));
        g.setColour(line);
        g.fillRect(area.withX(area.getRight() - 1.0f).withWidth(1.0f));

        if (note % 12 == 0) // octave labels on the Cs, small and dim
        {
            g.setColour(juce::Colour(0xff85857f));
            g.setFont(theme::ui(juce::jmin(9.5f, area.getWidth() * 0.5f)));
            g.drawText(juce::MidiMessage::getMidiNoteName(note, true, true, 3), area.withTrimmedBottom(5.0f),
                       juce::Justification::centredBottom, false);
        }
    }

    void drawBlackNote(int, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver, juce::Colour) override
    {
        g.setColour(juce::Colours::black);
        g.fillRect(area);
        const auto top = area.reduced(area.getWidth() * 0.12f, 0.0f).withTrimmedBottom(area.getHeight() * 0.1f);
        juce::ColourGradient gloss(juce::Colour(0xff3a3b3e), 0.0f, top.getY(), juce::Colour(0xff121213), 0.0f, top.getBottom(), false);
        g.setGradientFill(gloss);
        g.fillRect(top);
        if (isDown)
        {
            g.setColour(findColour(keyDownOverlayColourId));
            g.fillRect(area);
        }
        else if (isOver)
        {
            g.setColour(juce::Colours::white.withAlpha(0.08f));
            g.fillRect(area);
        }
    }
};

KeyboardStrip::KeyboardStrip(RacsoProcessor& proc) : SectionBase("KEYBOARD", theme::neutral), proc_(proc)
{
    keys_ = std::make_unique<Keys>(proc.keyboardState());
    keys_->setScrollButtonsVisible(false);
    keys_->setAvailableRange(lowestKey_, lowestKey_ + kKeysShown - 1);
    keys_->setVelocity(0.8f, true);
    keys_->setMidiChannel(1);
    keys_->setWantsKeyboardFocus(false);
    addAndMakeVisible(*keys_);

    down_ = std::make_unique<OctaveButton>(false);
    up_ = std::make_unique<OctaveButton>(true);
    down_->onClick = [this] { shiftOctave(-1); };
    up_->onClick = [this] { shiftOctave(1); };
    addAndMakeVisible(*down_);
    addAndMakeVisible(*up_);

    pitch_.onChange = [this](float v) { proc_.sendPitchBend(v); };
    mod_.onChange = [this](float v) { proc_.sendModWheel(v); };
    addAndMakeVisible(pitch_);
    addAndMakeVisible(mod_);

    lastHostSerial_ = proc_.hostWheelSerial();
    startTimerHz(30);
}

KeyboardStrip::~KeyboardStrip()
{
    stopTimer();
    // Release anything still held with the mouse so no note hangs when the editor closes.
    proc_.keyboardState().allNotesOff(1);
}

juce::MidiKeyboardComponent& KeyboardStrip::keys() noexcept { return *keys_; }

void KeyboardStrip::shiftOctave(int delta)
{
    lowestKey_ = juce::jlimit(0, 120 - kKeysShown, lowestKey_ + 12 * delta); // C-1 .. C5 starts
    keys_->setAvailableRange(lowestKey_, lowestKey_ + kKeysShown - 1);
    down_->setEnabled(lowestKey_ > 0);
    up_->setEnabled(lowestKey_ < 120 - kKeysShown);
}

void KeyboardStrip::timerCallback()
{
    const auto serial = proc_.hostWheelSerial();
    if (serial == lastHostSerial_)
        return;
    lastHostSerial_ = serial;
    if (!pitch_.isMouseButtonDown())
        pitch_.setValue(proc_.lastHostPitchBend(), juce::dontSendNotification);
    if (!mod_.isMouseButtonDown())
        mod_.setValue(proc_.lastHostModWheel(), juce::dontSendNotification);
}

void KeyboardStrip::layoutContent()
{
    const auto c = content();
    constexpr int wheelW = 22, wheelGap = 12, labelH = 14;
    int x = c.getX() + 4;
    pitch_.setBounds(x, c.getY(), wheelW, c.getHeight() - labelH);
    x += wheelW + wheelGap;
    mod_.setBounds(x, c.getY(), wheelW, c.getHeight() - labelH);
    x += wheelW + 16;

    auto keysArea = juce::Rectangle<int>(x, c.getY(), c.getRight() - x, c.getHeight());
    down_->setBounds(keysArea.removeFromLeft(kOctaveButtonW));
    up_->setBounds(keysArea.removeFromRight(kOctaveButtonW));
    keysArea.reduce(3, 0);
    keys_->setBounds(keysArea);
    keys_->setKeyWidth(static_cast<float>(keysArea.getWidth()) / (7.0f * kVisibleOctaves));
}

void KeyboardStrip::paint(juce::Graphics& g)
{
    SectionBase::paint(g);
    g.setFont(theme::ui(10.5f).withExtraKerningFactor(0.1f));
    g.setColour(theme::textDim);
    for (auto* w : { &pitch_, &mod_ })
        g.drawText(w == &pitch_ ? "PITCH" : "MOD", juce::Rectangle<int>(w->getX() - 10, w->getBottom() + 1, w->getWidth() + 20, 13),
                   juce::Justification::centred, false);
}
} // namespace racso
