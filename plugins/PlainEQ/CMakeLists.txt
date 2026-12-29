project(PlainEQ VERSION 0.1.0 LANGUAGES C CXX)

# DSP core, free of JUCE: the plugin, the demo page and the tests build the same code
add_library(eq_dsp STATIC Source/dsp/EqEngine.cpp)
target_include_directories(eq_dsp PUBLIC Source/dsp)
if(MSVC)
    target_compile_options(eq_dsp PRIVATE /W4 /fp:fast)
endif()

# DSP tests
add_executable(PlainEQTests Tests/DspTests.cpp)
target_link_libraries(PlainEQTests PRIVATE eq_dsp)
add_test(NAME PlainEQTests COMMAND PlainEQTests)

juce_add_plugin(PlainEQ
    COMPANY_NAME                "infraeqnc"
    PLUGIN_MANUFACTURER_CODE    Nfrq
    PLUGIN_CODE                 Pleq
    FORMATS                     VST3
    PRODUCT_NAME                "PlainEQ"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Fx EQ
    COPY_PLUGIN_AFTER_BUILD     FALSE)   # packaged as a zip instead (see vst3_package below)

set(EQ_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/EqView.cpp)
target_sources(PlainEQ PRIVATE ${EQ_SOURCES})
target_include_directories(PlainEQ PRIVATE "${CMAKE_SOURCE_DIR}/shared")

vst3_package(PlainEQ DEST "${VST3_ZIP_DIR}" SNAPSHOTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Snapshots")

target_compile_definitions(PlainEQ PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_FLAC=0          # the plugins read no audio files
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(PlainEQ
    PRIVATE
        eq_dsp
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offscreen screenshot tool for checking the editor layout (not built by default)
juce_add_console_app(PlainEQShot PRODUCT_NAME "PlainEQShot")
set_target_properties(PlainEQShot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(PlainEQShot PRIVATE Tests/Snapshot.cpp ${EQ_SOURCES})
target_compile_definitions(PlainEQShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(PlainEQShot PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(PlainEQShot PRIVATE eq_dsp juce::juce_audio_utils juce::juce_recommended_config_flags)

# What a host sees: latency before prepareToPlay, reset, saved state
infraeqnc_host_tests(PlainEQ ${EQ_SOURCES} LIBS eq_dsp)
# Points in the picture, the numbers, presets, saved state
infraeqnc_juce_test(PlainEQViewTests Tests/ViewTests.cpp ${EQ_SOURCES} LIBS eq_dsp)
add_test(NAME PlainEQViewTests COMMAND PlainEQViewTests)
infraeqnc_all_tests(PlainEQ PlainEQTests PlainEQHostTests PlainEQViewTests)
