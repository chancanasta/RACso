add_library(racso_dsp STATIC
    Engine.cpp
    Engine.h)

target_include_directories(racso_dsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(racso_dsp PUBLIC cxx_std_20)
target_compile_definitions(racso_dsp PUBLIC ${RACSO_JUCE_DEFINITIONS})
target_link_libraries(racso_dsp
    PUBLIC
        juce::juce_core
        juce::juce_audio_basics
        juce::juce_audio_processors)
racso_apply_flags(racso_dsp)
