cmake_minimum_required(VERSION 3.25)

# Static MSVC runtime everywhere (own code, JUCE, Catch2) so binaries are self-contained
# and no target mixes runtime flavours. Must be set before any target is created.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(RACso VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)

FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.7.1
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE Catch2)

# Warning / codegen flags for RACso's own code only (never JUCE or Catch2 sources).
set(RACSO_OWN_COMPILE_OPTIONS "")
if(MSVC)
    set(RACSO_OWN_COMPILE_OPTIONS /W4 /permissive- /fp:fast)
endif()

# Target-wide: only for targets that contain no JUCE module sources (racso_dsp, racso_tests).
function(racso_apply_flags target)
    target_compile_options(${target} PRIVATE ${RACSO_OWN_COMPILE_OPTIONS})
endfunction()

# Per-source: for targets that must compile JUCE code themselves (the juce_add_plugin target).
function(racso_apply_source_flags)
    set_source_files_properties(${ARGN} PROPERTIES COMPILE_OPTIONS "${RACSO_OWN_COMPILE_OPTIONS}")
endfunction()

# Definitions every target that compiles JUCE module code must agree on.
set(RACSO_JUCE_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

include(cmake/Asio.cmake) # appends JUCE_ASIO=1 and sets RACSO_ASIO_INCLUDE_DIR when the ASIO SDK is present
include(cmake/Vst2.cmake) # sets RACSO_HAS_VST2 (and the juce_vst2_sdk target) when the VST2 SDK is present

enable_testing()

add_subdirectory(src/juce)
add_subdirectory(src/dsp)
add_subdirectory(src/plugin)
add_subdirectory(src/ui)
add_subdirectory(tools/render)
add_subdirectory(tests)
