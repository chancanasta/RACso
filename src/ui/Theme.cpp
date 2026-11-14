#include "ui/Theme.h"

#include "RacsoFonts.h"

namespace racso::theme
{
namespace
{
// Typefaces live for one JUCE GUI session and are released by shutdownJuce_GUI(), never by
// static destruction after the platform font back end has gone.
class Typefaces final : public juce::DeletedAtShutdown
{
public:
    Typefaces()
        : righteous(juce::Typeface::createSystemTypefaceFor(RacsoFonts::RighteousRegular_ttf,
                                                            RacsoFonts::RighteousRegular_ttfSize)),
          varela(juce::Typeface::createSystemTypefaceFor(RacsoFonts::VarelaRoundRegular_ttf,
                                                         RacsoFonts::VarelaRoundRegular_ttfSize))
    {
    }
    ~Typefaces() override { clearSingletonInstance(); }

    juce::Typeface::Ptr righteous, varela;

    JUCE_DECLARE_SINGLETON_SINGLETHREADED_MINIMAL_INLINE(Typefaces)
};
} // namespace

juce::Typeface::Ptr wordmarkTypeface() { return Typefaces::getInstance()->righteous; }
juce::Typeface::Ptr uiTypeface() { return Typefaces::getInstance()->varela; }

juce::Font wordmark(float height) { return juce::Font(juce::FontOptions(wordmarkTypeface()).withHeight(height)); }
juce::Font ui(float height) { return juce::Font(juce::FontOptions(uiTypeface()).withHeight(height)); }

juce::Font mono(float height)
{
    return juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), height, juce::Font::plain));
}
} // namespace racso::theme
