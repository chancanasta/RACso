# Processor sources are kept in one variable so a later task can move them into a
# static lib (racso_plugin_core) that tests link without touching the plugin target.
set(RACSO_PROCESSOR_SOURCES
    PluginProcessor.cpp
    PluginProcessor.h)

set(RACSO_EDITOR_SOURCES
    PluginEditor.cpp
    PluginEditor.h)

juce_add_plugin(RACso
    COMPANY_NAME "RACso Audio"
    BUNDLE_ID com.racsoaudio.racso
    PRODUCT_NAME "RACso"
    PLUGIN_MANUFACTURER_CODE Rcau
    PLUGIN_CODE Rcso
    FORMATS VST3 Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(RACso PRIVATE ${RACSO_PROCESSOR_SOURCES} ${RACSO_EDITOR_SOURCES})
target_include_directories(RACso PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)

target_compile_definitions(RACso PUBLIC
    ${RACSO_JUCE_DEFINITIONS}
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(RACso
    PRIVATE
        racso_dsp
        juce::juce_audio_utils
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
racso_apply_flags(RACso)
