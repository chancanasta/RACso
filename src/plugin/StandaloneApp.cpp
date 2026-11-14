// RACso Standalone: a juce::JUCEApplication around juce::StandalonePluginHolder / StandaloneFilterWindow
// (JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1 replaces JUCE's default app; the JUCE wrapper still
// provides main()). Compared with the default app it
//   - keeps its settings in %APPDATA%\RACso\standalone.settings (audio device state incl. ASIO, the
//     enabled MIDI inputs, window position and size, the plug-in state); on the very first run
//     (no saved device state) every available MIDI input is enabled,
//   - runs with zero audio inputs, so JUCE's "audio input is muted" banner never appears,
//   - starts on the patch named by the processor's Settings "lastPatch" when there is no saved state,
//   - lets the header's MENU open the audio / MIDI settings dialog (RacsoEditor::audioSettingsHandler).

#include <juce_core/system/juce_TargetPlatform.h>

#if JucePlugin_Build_Standalone

// RACso headers first: after the plug-in client headers below, juce::Component no longer resolves in them.
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

#include <juce_audio_plugin_client/detail/juce_CheckSettingMacros.h>

#include <juce_audio_plugin_client/detail/juce_IncludeSystemHeaders.h>
#include <juce_audio_plugin_client/detail/juce_IncludeModuleHeaders.h>
#include <juce_audio_plugin_client/detail/juce_PluginUtilities.h>

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace
{
class RacsoStandaloneApp final : public juce::JUCEApplication
{
public:
    RacsoStandaloneApp()
    {
        // Windows: <user app data>\RACso\standalone.settings.
        juce::PropertiesFile::Options options;
        options.applicationName = "standalone";
        options.folderName = "RACso";
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        settings_ = std::make_unique<juce::PropertiesFile>(options);
    }

    const juce::String getApplicationName() override { return juce::CharPointer_UTF8(JucePlugin_Name); }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return true; }
    void anotherInstanceStarted(const juce::String&) override {}

    void initialise(const juce::String&) override
    {
        racso::RacsoEditor::audioSettingsHandler = []
        {
            if (auto* holder = juce::StandalonePluginHolder::getInstance())
                holder->showAudioSettingsDialog();
        };

        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            jassertfalse; // no display: run the audio / MIDI side without a window
            holderOnly_ = createPluginHolder();
            return;
        }

        mainWindow_ = std::make_unique<juce::StandaloneFilterWindow>(
            getApplicationName(), juce::LookAndFeel::getDefaultLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId),
            createPluginHolder());
        restoreWindowSize();
        mainWindow_->setVisible(true);
    }

    void shutdown() override
    {
        racso::RacsoEditor::audioSettingsHandler = nullptr;
        saveWindowSize();
        holderOnly_ = nullptr;
        mainWindow_ = nullptr; // saves the audio device state and window position into settings_
        settings_->saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (holderOnly_ != nullptr)
            holderOnly_->savePluginState();
        if (mainWindow_ != nullptr)
            mainWindow_->pluginHolder->savePluginState();

        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
        {
            juce::Timer::callAfterDelay(100,
                                        []
                                        {
                                            if (auto* app = juce::JUCEApplicationBase::getInstance())
                                                app->systemRequestedQuit();
                                        });
        }
        else
        {
            quit();
        }
    }

private:
    static constexpr const char* kWindowW = "windowW";
    static constexpr const char* kWindowH = "windowH";

    std::unique_ptr<juce::StandalonePluginHolder> createPluginHolder()
    {
        // Without a saved plug-in state (first run, or after "Reset to default state") start on the
        // last loaded patch; otherwise the saved state already holds the sound as it was left.
        const bool hadState = settings_->getValue("filterState").isNotEmpty();
        // The audio device state (JUCE's "audioSetup" entry) also holds which MIDI inputs are enabled.
        const bool hadDeviceState = settings_->getValue("audioSetup").isNotEmpty();

        // RACso is a synth: no audio inputs, stereo out. (With 0 inputs there is no feedback loop,
        // so JUCE shows neither its "audio input is muted" banner nor the mute switch.)
        const juce::Array<juce::StandalonePluginHolder::PluginInOuts> channels { { 0, 2 } };
        auto holder = std::make_unique<juce::StandalonePluginHolder>(settings_.get(), false, juce::String(), nullptr, channels, false);

        // First run: a synth that hears none of the connected keyboards is useless, so enable every
        // available MIDI input once. From then on the saved selection (the user's choice in the
        // audio / MIDI settings dialog) is restored as it was; later changes are theirs to make.
        if (!hadDeviceState)
            for (const auto& device : juce::MidiInput::getAvailableDevices())
                holder->deviceManager.setMidiInputDeviceEnabled(device.identifier, true);

        if (!hadState)
            if (auto* processor = dynamic_cast<racso::RacsoProcessor*>(holder->processor.get()))
                processor->restoreLastPatch();
        return holder;
    }

    void saveWindowSize()
    {
        if (mainWindow_ == nullptr)
            return;
        if (auto* processor = mainWindow_->getAudioProcessor())
            if (auto* editor = processor->getActiveEditor())
            {
                settings_->setValue(kWindowW, editor->getWidth());
                settings_->setValue(kWindowH, editor->getHeight());
            }
    }

    // The editor restores its own size from the UI settings; the standalone settings win when they
    // hold one (the editor's constrainer keeps the aspect ratio and size limits).
    void restoreWindowSize()
    {
        const int w = settings_->getIntValue(kWindowW, 0), h = settings_->getIntValue(kWindowH, 0);
        if (w < racso::RacsoEditor::kMinW || w > racso::RacsoEditor::kMaxW || h < racso::RacsoEditor::kMinH || h > racso::RacsoEditor::kMaxH)
            return;
        auto* processor = mainWindow_->getAudioProcessor();
        auto* editor = processor != nullptr ? processor->getActiveEditor() : nullptr;
        if (editor == nullptr || (editor->getWidth() == w && editor->getHeight() == h))
            return;

        editor->setBoundsConstrained(editor->getBounds().withSize(w, h));
        // The window grew or shrank from its top-left corner: keep it on its screen.
        const auto bounds = mainWindow_->getBounds();
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(bounds))
            mainWindow_->setTopLeftPosition(bounds.constrainedWithin(display->userArea).getPosition());
    }

    std::unique_ptr<juce::PropertiesFile> settings_; // outlives the holder and the window
    std::unique_ptr<juce::StandaloneFilterWindow> mainWindow_;
    std::unique_ptr<juce::StandalonePluginHolder> holderOnly_;
};
} // namespace

// JUCE's standalone wrapper (JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP) expects this symbol.
juce::JUCEApplicationBase* juce_CreateApplication() { return new RacsoStandaloneApp(); }

#endif
