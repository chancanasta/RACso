add_executable(racso_tests
    test_smoke.cpp)

target_compile_definitions(racso_tests PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(racso_tests PRIVATE racso_dsp Catch2::Catch2WithMain)
racso_apply_flags(racso_tests)

include(CTest)
include(Catch)
catch_discover_tests(racso_tests)
