# ---------------------------------------------------------------------------------------------
# Optional VST2 output for the plugin (Windows).
#
# Steinberg withdrew the VST2 SDK license in 2018 and it cannot be redistributed, so it is not
# part of this repository: obtain a copy of the legacy VST2.4 SDK yourself and unzip it to
# third_party/VST2_SDK (third_party/ is git-ignored), or point RACSO_VST2_SDK_DIR at it. When
# <dir>/pluginterfaces/vst2.x/aeffect.h exists, juce_set_vst2_sdk_path() is called and
# RACSO_HAS_VST2 is set so src/plugin/CMakeLists.txt adds VST to the plugin's FORMATS; otherwise
# RACso builds without a VST2 target.
set(RACSO_VST2_SDK_DIR "${CMAKE_SOURCE_DIR}/third_party/VST2_SDK" CACHE PATH
    "Steinberg VST2.4 SDK folder (the one containing pluginterfaces/vst2.x/aeffect.h)")

set(RACSO_HAS_VST2 FALSE)
if(WIN32 AND EXISTS "${RACSO_VST2_SDK_DIR}/pluginterfaces/vst2.x/aeffect.h")
    juce_set_vst2_sdk_path("${RACSO_VST2_SDK_DIR}")
    set(RACSO_HAS_VST2 TRUE)
    message(STATUS "VST2 SDK found: ${RACSO_VST2_SDK_DIR} (building VST2)")
else()
    message(STATUS "VST2 SDK not found: building without VST2")
endif()
