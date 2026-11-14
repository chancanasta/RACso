add_executable(racso_tests
    test_smoke.cpp
    test_params.cpp
    test_wavetable.cpp
    test_oscillator.cpp
    test_filter.cpp
    test_envelope.cpp
    test_lfo.cpp
    test_voice.cpp
    test_voicemanager.cpp
    test_modmatrix.cpp
    test_engine.cpp
    test_arp.cpp
    test_fx.cpp
    test_patch.cpp
    test_ui_layout.cpp
    test_ui_binding.cpp
    test_ui_snapshot.cpp
    test_harmonic_editor.cpp
    test_midilearn.cpp
    test_browser.cpp
    test_popovers.cpp
    test_qwerty.cpp
    test_standalone.cpp
    test_presets.cpp
    test_benchmark.cpp)

target_link_libraries(racso_tests PRIVATE racso_dsp racso_plugin_core racso_ui Catch2::Catch2WithMain)
# The hidden [.ui-snapshot] test writes its PNGs into the source tree (docs/superpowers/checks).
target_compile_definitions(racso_tests PRIVATE RACSO_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
racso_apply_flags(racso_tests)

include(CTest)
include(Catch)
catch_discover_tests(racso_tests)
