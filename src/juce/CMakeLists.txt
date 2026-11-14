# Shared static library that compiles the JUCE module sources exactly once, WITHOUT
# RACso's own-code flags (/W4 /permissive- /fp:fast). Non-plugin targets (racso_dsp,
# racso_tests, later racso_plugin_core ...) link this instead of the juce:: module targets,
# which would recompile the module .cpp files into every consumer.
set(RACSO_JUCE_MODULES
    juce_core
    juce_events
    juce_data_structures
    juce_graphics
    juce_gui_basics
    juce_gui_extra
    juce_audio_basics
    juce_audio_formats
    juce_audio_processors
    juce_audio_devices
    juce_audio_utils)

add_library(racso_juce STATIC racso_juce.cpp)
target_compile_features(racso_juce PUBLIC cxx_std_20)
target_compile_definitions(racso_juce PUBLIC ${RACSO_JUCE_DEFINITIONS})

# Modules are linked PRIVATE so their INTERFACE_SOURCES compile into racso_juce only;
# their include dirs and definitions are re-exported PUBLIC by hand so consumers get
# the headers without getting the sources.
foreach(module IN LISTS RACSO_JUCE_MODULES)
    target_link_libraries(racso_juce PRIVATE juce::${module})
    target_include_directories(racso_juce SYSTEM PUBLIC
        "$<TARGET_PROPERTY:juce::${module},INTERFACE_INCLUDE_DIRECTORIES>")
    target_compile_definitions(racso_juce PUBLIC
        "$<TARGET_PROPERTY:juce::${module},INTERFACE_COMPILE_DEFINITIONS>")
endforeach()

target_link_libraries(racso_juce PRIVATE juce::juce_recommended_config_flags)

# ASIO (see cmake/Asio.cmake): juce_audio_devices compiles its ASIO backend here when JUCE_ASIO=1.
if(RACSO_ASIO_INCLUDE_DIR)
    target_include_directories(racso_juce SYSTEM PRIVATE "${RACSO_ASIO_INCLUDE_DIR}")
endif()
