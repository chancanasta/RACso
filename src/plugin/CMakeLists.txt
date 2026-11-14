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
target_compile_definitions(RACso PRIVATE
    ${RACSO_JUCE_DEFINITIONS})

target_link_libraries(RACso
    PRIVATE
        racso_dsp
        juce::juce_audio_utils
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
# The plugin target compiles its own copy of the JUCE module / plugin-client sources, so the
# own-code flags go on RACso's source files only, never target-wide.
racso_apply_source_flags(${RACSO_PROCESSOR_SOURCES} ${RACSO_EDITOR_SOURCES})
