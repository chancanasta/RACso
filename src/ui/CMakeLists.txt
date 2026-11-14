# ---------------------------------------------------------------------------------------------
# Embedded UI fonts (SIL Open Font License; licence texts in assets/fonts/OFL-*.txt):
#   RacsoFonts::RighteousRegular_ttf    (wordmark)
#   RacsoFonts::VarelaRoundRegular_ttf  (all other UI text)
juce_add_binary_data(RacsoFonts
    NAMESPACE RacsoFonts
    HEADER_NAME RacsoFonts.h
    SOURCES
        "${PROJECT_SOURCE_DIR}/assets/fonts/Righteous-Regular.ttf"
        "${PROJECT_SOURCE_DIR}/assets/fonts/VarelaRound-Regular.ttf")

# ---------------------------------------------------------------------------------------------
# racso_ui: the editor and every UI building block (theme, look-and-feel, widgets, layout).
# Own sources only: JUCE headers come from racso_juce (via racso_plugin_core -> racso_dsp),
# whose JUCE module objects are compiled once there. Linked by the plugin and by racso_tests.
add_library(racso_ui STATIC
    Theme.cpp
    Theme.h
    RacsoLookAndFeel.cpp
    RacsoLookAndFeel.h
    PanelLayout.cpp
    PanelLayout.h
    widgets/Knob.cpp
    widgets/Knob.h
    widgets/Lcd.cpp
    widgets/Lcd.h
    widgets/Switch.cpp
    widgets/Switch.h
    widgets/Stepper.cpp
    widgets/Stepper.h
    widgets/WaveDisplay.cpp
    widgets/WaveDisplay.h
    widgets/Wheel.cpp
    widgets/Wheel.h
    sections/SectionBase.cpp
    sections/SectionBase.h
    sections/HeaderBar.cpp
    sections/HeaderBar.h
    sections/OscSection.cpp
    sections/OscSection.h
    sections/MixSection.cpp
    sections/MixSection.h
    sections/FilterSection.cpp
    sections/FilterSection.h
    sections/EnvSection.cpp
    sections/EnvSection.h
    sections/LfoSection.cpp
    sections/LfoSection.h
    sections/ArpSection.cpp
    sections/ArpSection.h
    sections/VoiceSection.cpp
    sections/VoiceSection.h
    sections/ModSection.cpp
    sections/ModSection.h
    sections/FxSection.cpp
    sections/FxSection.h
    sections/MacroSection.cpp
    sections/MacroSection.h
    sections/MasterSection.cpp
    sections/MasterSection.h
    sections/KeyboardStrip.cpp
    sections/KeyboardStrip.h
    ModRings.cpp
    ModRings.h
    popovers/HarmonicEditor.cpp
    popovers/HarmonicEditor.h
    popovers/OverlayCard.cpp
    popovers/OverlayCard.h
    popovers/ModControls.cpp
    popovers/ModControls.h
    popovers/ModMatrixPanel.cpp
    popovers/ModMatrixPanel.h
    popovers/MacroPanel.cpp
    popovers/MacroPanel.h
    popovers/PresetDialogs.cpp
    popovers/PresetDialogs.h
    popovers/PatchBrowser.cpp
    popovers/PatchBrowser.h
    "${PROJECT_SOURCE_DIR}/src/plugin/PluginEditor.cpp"
    "${PROJECT_SOURCE_DIR}/src/plugin/PluginEditor.h")

target_compile_features(racso_ui PUBLIC cxx_std_20)
target_link_libraries(racso_ui
    PUBLIC racso_plugin_core
    PRIVATE RacsoFonts)
racso_apply_flags(racso_ui)
