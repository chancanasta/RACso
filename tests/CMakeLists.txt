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
    test_patch.cpp)

target_link_libraries(racso_tests PRIVATE racso_dsp racso_plugin_core Catch2::Catch2WithMain)
racso_apply_flags(racso_tests)

include(CTest)
include(Catch)
catch_discover_tests(racso_tests)
