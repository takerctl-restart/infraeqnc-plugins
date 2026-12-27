project(Reverb VERSION 0.1.0 LANGUAGES C CXX)

# DSP core, free of JUCE: the plugin, the demo page and the tests build the same code
add_library(reverb_dsp STATIC Source/dsp/ReverbEngine.cpp)
target_include_directories(reverb_dsp PUBLIC Source/dsp)
# Room hears its first reflections the way SpacePan does: the same image sources and head model
target_link_libraries(reverb_dsp PUBLIC space_dsp)
if(MSVC)
    target_compile_options(reverb_dsp PRIVATE /W4 /fp:fast)
endif()

# DSP tests. --measure prints the figures behind them, --render writes listening examples
add_executable(ReverbTests Tests/DspTests.cpp)
target_link_libraries(ReverbTests PRIVATE reverb_dsp)
add_test(NAME ReverbTests COMMAND ReverbTests)
infraeqnc_all_tests(Reverb ReverbTests)
