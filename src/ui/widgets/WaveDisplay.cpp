#include "ui/widgets/WaveDisplay.h"

#include <cmath>

#include "dsp/Choices.h"
#include "ui/Theme.h"

namespace racso
{
namespace
{
// One cycle of a custom recipe, peak-normalised like the bank's tables (silent if all zero).
void customCycle(const std::array<float, kCustomHarmonics>& h, std::array<float, WaveDisplay::kPoints>& out)
{
    float peak = 0.0f;
    for (int i = 0; i < WaveDisplay::kPoints; ++i)
    {
        const double t = static_cast<double>(i) / WaveDisplay::kPoints;
        double v = 0.0;
        for (int n = 1; n <= kCustomHarmonics; ++n)
            if (h[static_cast<size_t>(n - 1)] != 0.0f)
                v += h[static_cast<size_t>(n - 1)] * std::sin(juce::MathConstants<double>::twoPi * n * t);
        out[static_cast<size_t>(i)] = static_cast<float>(v);
        peak = juce::jmax(peak, std::abs(static_cast<float>(v)));
    }
    if (peak > 1.0e-6f)
        for (auto& v : out)
            v /= peak;
}

void tableCycle(const WaveTable& t, std::array<float, WaveDisplay::kPoints>& out)
{
    for (int i = 0; i < WaveDisplay::kPoints; ++i)
        out[static_cast<size_t>(i)] = t.read(static_cast<double>(i) / WaveDisplay::kPoints, MipBlend {});
}
} // namespace

WaveDisplay::WaveDisplay(WaveBank& bank, juce::AudioProcessorValueTreeState& apvts, const juce::String& waveId,
                         const juce::String& shapeId, const juce::String& pwId, juce::Colour accent)
    : bank_(bank),
      wave_(apvts.getRawParameterValue(waveId)),
      shape_(apvts.getRawParameterValue(shapeId)),
      pw_(apvts.getRawParameterValue(pwId)),
      accent_(accent)
{
    jassert(wave_ != nullptr && shape_ != nullptr && pw_ != nullptr);
    setTitle("Waveform");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setRepaintsOnMouseActivity(true);
    refresh();
    startTimerHz(30);
}

WaveDisplay::~WaveDisplay() { stopTimer(); }

bool WaveDisplay::refresh()
{
    if (wave_ == nullptr || shape_ == nullptr || pw_ == nullptr)
        return false;

    const int wave = juce::jlimit(0, static_cast<int>(Waveform::Count) - 1, juce::roundToInt(wave_->load()));
    const float shape = shape_->load();
    const float pw = pw_->load();
    const int customIndex = wave - static_cast<int>(Waveform::Custom1);

    std::array<float, kCustomHarmonics> a {}, b {};
    if (customIndex >= 0 || shape > 0.0f) // the custom recipes are only read when they matter
    {
        const auto h = bank_.customHarmonics();
        if (customIndex >= 0)
        {
            a = h[static_cast<size_t>(customIndex)];
            b = h[static_cast<size_t>((customIndex + 1) % kNumCustomWaves)];
        }
        else
        {
            b = h[0];
        }
    }

    const bool pwMatters = wave == static_cast<int>(Waveform::Pulse);
    if (wave == lastWave_ && juce::approximatelyEqual(shape, lastShape_) && (!pwMatters || juce::approximatelyEqual(pw, lastPw_))
        && a == lastA_ && b == lastB_)
        return false;

    lastWave_ = wave;
    lastShape_ = shape;
    lastPw_ = pw;
    lastA_ = a;
    lastB_ = b;
    rebuild();
    return true;
}

void WaveDisplay::rebuild()
{
    std::array<float, kPoints> first {}, next {};
    switch (static_cast<Waveform>(lastWave_))
    {
        case Waveform::Saw: tableCycle(bank_.saw(), first); break;
        case Waveform::Triangle: tableCycle(bank_.triangle(), first); break;
        case Waveform::Sine: tableCycle(bank_.sine(), first); break;
        case Waveform::Pulse:
        {
            // As the oscillator: gain * (saw(t + pw) - saw(t)).
            const float pw = juce::jlimit(0.05f, 0.95f, lastPw_);
            const float gain = 0.5f / juce::jmax(pw, 1.0f - pw);
            for (int i = 0; i < kPoints; ++i)
            {
                const double t = static_cast<double>(i) / kPoints;
                double shifted = t + pw;
                if (shifted >= 1.0)
                    shifted -= 1.0;
                first[static_cast<size_t>(i)] = gain * (bank_.saw().read(shifted, MipBlend {}) - bank_.saw().read(t, MipBlend {}));
            }
            break;
        }
        default: customCycle(lastA_, first); break;
    }

    const float shape = juce::jlimit(0.0f, 1.0f, lastShape_);
    if (shape > 0.0f)
    {
        customCycle(lastB_, next);
        for (int i = 0; i < kPoints; ++i)
            first[static_cast<size_t>(i)] += (next[static_cast<size_t>(i)] - first[static_cast<size_t>(i)]) * shape;
    }

    samples_ = first;
    ++rebuilds_;
    rebuildPath();
    repaint();
}

void WaveDisplay::rebuildPath()
{
    trace_.clear();
    const auto area = getLocalBounds().toFloat().reduced(6.0f, 6.0f);
    if (area.isEmpty())
        return;
    for (int i = 0; i <= kPoints; ++i)
    {
        const float v = samples_[static_cast<size_t>(i % kPoints)];
        const float x = area.getX() + area.getWidth() * static_cast<float>(i) / kPoints;
        const float y = area.getCentreY() - juce::jlimit(-1.05f, 1.05f, v) * area.getHeight() * 0.5f;
        if (i == 0)
            trace_.startNewSubPath(x, y);
        else
            trace_.lineTo(x, y);
    }
}

void WaveDisplay::resized() { rebuildPath(); }

void WaveDisplay::mouseUp(const juce::MouseEvent& e)
{
    if (onClick && !e.mods.isPopupMenu() && getLocalBounds().contains(e.getPosition()))
        onClick();
}

void WaveDisplay::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff060606));
    g.fillRoundedRectangle(b, 4.0f);
    const auto glass = b.reduced(1.5f);
    juce::ColourGradient bg(theme::lcdBg.brighter(0.05f), 0.0f, glass.getY(), theme::lcdBg.darker(0.35f), 0.0f, glass.getBottom(), false);
    g.setGradientFill(bg);
    g.fillRoundedRectangle(glass, 3.0f);

    // Faint graticule: centre line and quarter marks.
    g.setColour(theme::lcdText.withAlpha(0.12f));
    g.fillRect(juce::Rectangle<float>(glass.getX() + 4.0f, glass.getCentreY(), glass.getWidth() - 8.0f, 1.0f));
    for (int q = 1; q < 4; ++q)
        g.fillRect(juce::Rectangle<float>(glass.getX() + glass.getWidth() * static_cast<float>(q) / 4.0f, glass.getY() + 4.0f, 1.0f,
                                          glass.getHeight() - 8.0f));

    g.setColour(theme::lcdText.withAlpha(0.25f));
    g.strokePath(trace_, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(theme::lcdText);
    g.strokePath(trace_, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (isMouseOver()) // clickable: opens the harmonic editor
    {
        g.setColour(accent_.withAlpha(0.6f));
        g.drawRoundedRectangle(glass, 3.0f, 1.0f);
    }
}
} // namespace racso
