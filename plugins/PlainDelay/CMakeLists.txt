project(PlainDelay VERSION 0.1.0 LANGUAGES C CXX)

# DSP core, free of JUCE: the plugin, the demo page and the tests build the same code
add_library(delay_dsp STATIC Source/dsp/DelayEngine.cpp)
target_include_directories(delay_dsp PUBLIC Source/dsp)
if(MSVC)
    target_compile_options(delay_dsp PRIVATE /W4 /fp:fast)
endif()

# DSP tests. --render writes listening examples
add_executable(PlainDelayTests Tests/DspTests.cpp)
target_link_libraries(PlainDelayTests PRIVATE delay_dsp)
add_test(NAME PlainDelayTests COMMAND PlainDelayTests)
infraeqnc_all_tests(PlainDelay PlainDelayTests)
