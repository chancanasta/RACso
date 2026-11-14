#include "ui/sections/KeyboardStrip.h"

#include <iterator>
#include <utility>
#include <vector>

#include "plugin/PluginProcessor.h"
#include "ui/Theme.h"

namespace racso
{
namespace
{
constexpr int kOctaveButtonW = 16;
constexpr int kKeysShown = 12 * KeyboardStrip::kVisibleOctaves; // C .. B, five octaves

// Semitone offset above the base C of each QWERTY note key, or -1 for any other character.
int qwertyOffset(juce::juce_wchar c) noexcept
{
    constexpr const char* layout = "awsedftgyhujkolp;"; // C C# D D# E F F# G G# A A# B C C# D D# E
    for (int i = 0; layout[i] != 0; ++i)
        if (static_cast<juce::juce_wchar>(layout[i]) == c)
            return i;
    return -1;
}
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
    keys_->clearKeyMappings(); // JUCE's own QWERTY mapping is replaced by ours (the strip's handlers)
    addAndMakeVisible(*keys_);
    // Only the standalone app owns its window's keyboard; a plug-in must leave the host's keys alone.
    setWantsKeyboardFocus(juce::JUCEApplicationBase::isStandaloneApp());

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
    releaseQwertyNotes();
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
    // Standalone: keep the keyboard for QWERTY play. When the window is active and nothing holds
    // focus (start-up, or a dialog / overlay that had it just closed), take it back.
    if (getWantsKeyboardFocus() && isShowing() && juce::Component::getCurrentlyFocusedComponent() == nullptr)
        if (auto* peer = getPeer())
            if (peer->isFocused())
                grabKeyboardFocus();

    const auto serial = proc_.hostWheelSerial();
    if (serial == lastHostSerial_)
        return;
    lastHostSerial_ = serial;
    if (!pitch_.isMouseButtonDown())
        pitch_.setValue(proc_.lastHostPitchBend(), juce::dontSendNotification);
    if (!mod_.isMouseButtonDown())
        mod_.setValue(proc_.lastHostModWheel(), juce::dontSendNotification);
}

bool KeyboardStrip::qwertyKeyDown(juce::juce_wchar key)
{
    key = juce::CharacterFunctions::toLowerCase(key);
    const int offset = qwertyOffset(key);
    const bool control = key == 'z' || key == 'x' || key == 'c' || key == 'v';
    if (offset < 0 && !control)
        return false;
    if (qwertyHeld_.count(key) != 0) // key repeat
        return true;

    if (offset >= 0)
    {
        const int note = qwertyBase_ + offset;
        qwertyHeld_[key] = note;
        proc_.keyboardState().noteOn(keys_->getMidiChannel(), note, static_cast<float>(qwertyVelocity()) / 127.0f);
        return true;
    }

    qwertyHeld_[key] = -1;
    if (key == 'z' || key == 'x')
    {
        qwertyBase_ = juce::jlimit(kQwertyMinBase, kQwertyMaxBase, qwertyBase_ + (key == 'x' ? 12 : -12));
        repaint();
    }
    else
    {
        constexpr int last = static_cast<int>(std::size(kQwertyVelocities)) - 1;
        qwertyVelocityIndex_ = juce::jlimit(0, last, qwertyVelocityIndex_ + (key == 'v' ? 1 : -1));
    }
    return true;
}

void KeyboardStrip::qwertyKeyUp(juce::juce_wchar key)
{
    const auto it = qwertyHeld_.find(juce::CharacterFunctions::toLowerCase(key));
    if (it == qwertyHeld_.end())
        return;
    const int note = it->second;
    qwertyHeld_.erase(it);
    if (note >= 0)
        proc_.keyboardState().noteOff(keys_->getMidiChannel(), note, 0.0f);
}

void KeyboardStrip::releaseQwertyNotes()
{
    // Notes are released through a copy: the note-off listeners must not see a half-cleared map.
    const auto held = std::exchange(qwertyHeld_, {});
    for (const auto& [key, note] : held)
        if (note >= 0)
            proc_.keyboardState().noteOff(keys_->getMidiChannel(), note, 0.0f);
}

bool KeyboardStrip::keyPressed(const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown())
        return false;
    // The text character is what the OS typed (layout aware); the key code is the fallback.
    const auto typed = key.getTextCharacter();
    const int code = key.getKeyCode();
    return qwertyKeyDown(typed != 0 ? typed : (code > 0 && code < 128 ? static_cast<juce::juce_wchar>(code) : 0));
}

bool KeyboardStrip::keyStateChanged(bool)
{
    // Key-up events are not delivered individually: poll the held keys.
    std::vector<juce::juce_wchar> up;
    for (const auto& [key, note] : qwertyHeld_)
        if (!juce::KeyPress(static_cast<int>(key)).isCurrentlyDown())
            up.push_back(key);
    for (const auto key : up)
        qwertyKeyUp(key);
    return !up.empty();
}

void KeyboardStrip::focusLost(FocusChangeType)
{
    releaseQwertyNotes();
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
    if (getWantsKeyboardFocus()) // standalone: where the A key plays (labelled as on the keyboard)
        g.drawText("QWERTY " + juce::MidiMessage::getMidiNoteName(qwertyBase_, true, true, 3),
                   getLocalBounds().removeFromTop(kTitleH).withTrimmedRight(kPad), juce::Justification::centredRight, false);
    for (auto* w : { &pitch_, &mod_ })
        g.drawText(w == &pitch_ ? "PITCH" : "MOD", juce::Rectangle<int>(w->getX() - 10, w->getBottom() + 1, w->getWidth() + 20, 13),
                   juce::Justification::centred, false);
}
} // namespace racso
