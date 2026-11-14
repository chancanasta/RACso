add_library(racso_dsp STATIC
    Arpeggiator.cpp
    Arpeggiator.h
    ChordMemory.cpp
    ChordMemory.h
    FloatChecks.h
    HostTransport.h
    fx/Chorus.cpp
    fx/Chorus.h
    fx/FdnReverb.cpp
    fx/FdnReverb.h
    fx/FxCommon.h
    fx/FxParams.h
    fx/StereoDelay.cpp
    fx/StereoDelay.h
    Limiter.h
    ModMatrix.cpp
    ModMatrix.h
    ParamSnapshot.cpp
    ParamSnapshot.h
    DualFilter.cpp
    DualFilter.h
    Envelope.cpp
    Envelope.h
    HalfBand.cpp
    HalfBand.h
    Engine.cpp
    Engine.h
    Choices.h
    Lfo.cpp
    Lfo.h
    ModTypes.h
    Noise.h
    Oscillator.cpp
    Oscillator.h
    Params.cpp
    Params.h
    Svf.h
    Tempo.h
    Voice.cpp
    Voice.h
    VoiceManager.cpp
    VoiceManager.h
    WaveBank.cpp
    WaveBank.h
    WaveTable.cpp
    WaveTable.h)

target_include_directories(racso_dsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(racso_dsp PUBLIC cxx_std_20)
target_link_libraries(racso_dsp PUBLIC racso_juce)
racso_apply_flags(racso_dsp)
