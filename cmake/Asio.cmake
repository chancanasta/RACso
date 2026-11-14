# ---------------------------------------------------------------------------------------------
# Optional ASIO support for the Standalone app (Windows).
#
# Steinberg's ASIO SDK cannot be redistributed, so it is not part of this repository: download it
# from Steinberg's developer site and unzip it to third_party/ASIOSDK (third_party/ is git-ignored),
# or point RACSO_ASIO_SDK_DIR at it. When <dir>/common/iasiodrv.h exists, every target that compiles
# juce_audio_devices gets JUCE_ASIO=1 (through RACSO_JUCE_DEFINITIONS) and <dir>/common on its include
# path (RACSO_ASIO_INCLUDE_DIR); otherwise RACso builds without ASIO.
set(RACSO_ASIO_SDK_DIR "${CMAKE_SOURCE_DIR}/third_party/ASIOSDK" CACHE PATH
    "Steinberg ASIO SDK folder (the one containing common/iasiodrv.h)")

set(RACSO_ASIO_INCLUDE_DIR "")
if(WIN32 AND EXISTS "${RACSO_ASIO_SDK_DIR}/common/iasiodrv.h")
    set(RACSO_ASIO_INCLUDE_DIR "${RACSO_ASIO_SDK_DIR}/common")
    list(APPEND RACSO_JUCE_DEFINITIONS JUCE_ASIO=1)
    message(STATUS "ASIO SDK found: ${RACSO_ASIO_SDK_DIR} (building with ASIO, JUCE_ASIO=1)")
else()
    message(STATUS "ASIO SDK not found: building without ASIO")
endif()
