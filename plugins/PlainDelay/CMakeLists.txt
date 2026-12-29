project(PlainDelay VERSION 0.2.0 LANGUAGES C CXX)

# DSP core, free of JUCE: the plugin, the demo page and the tests build the same code
add_library(delay_dsp STATIC Source/dsp/DelayEngine.cpp)
target_include_directories(delay_dsp PUBLIC Source/dsp)
if(MSVC)
    target_compile_options(delay_dsp PRIVATE /W4 /fp:fast)
endif()

juce_add_plugin(PlainDelay
    COMPANY_NAME                "infraeqnc"
    PLUGIN_MANUFACTURER_CODE    Nfrq
    PLUGIN_CODE                 Dlay
    FORMATS                     VST3
    PRODUCT_NAME                "PlainDelay"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Fx Delay
    COPY_PLUGIN_AFTER_BUILD     FALSE)   # packaged as a zip instead (see vst3_package below)

set(DELAY_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/DelayView.cpp)
target_sources(PlainDelay PRIVATE ${DELAY_SOURCES})
target_include_directories(PlainDelay PRIVATE "${CMAKE_SOURCE_DIR}/shared")

vst3_package(PlainDelay DEST "${VST3_ZIP_DIR}" SNAPSHOTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Snapshots")

target_compile_definitions(PlainDelay PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_FLAC=0          # the plugins read no audio files
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(PlainDelay
    PRIVATE
        delay_dsp
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# DSP tests. --render writes listening examples
add_executable(PlainDelayTests Tests/DspTests.cpp)
target_link_libraries(PlainDelayTests PRIVATE delay_dsp)
add_test(NAME PlainDelayTests COMMAND PlainDelayTests)

# Offscreen screenshot tool for checking the editor layout (not built by default)
juce_add_console_app(PlainDelayShot PRODUCT_NAME "PlainDelayShot")
set_target_properties(PlainDelayShot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(PlainDelayShot PRIVATE Tests/Snapshot.cpp ${DELAY_SOURCES})
target_compile_definitions(PlainDelayShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(PlainDelayShot PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(PlainDelayShot PRIVATE delay_dsp juce::juce_audio_utils juce::juce_recommended_config_flags)

# What a host sees: latency before prepareToPlay, reset, saved state
infraeqnc_host_tests(PlainDelay ${DELAY_SOURCES} LIBS delay_dsp)
# Dragging in the picture, presets, synced times
infraeqnc_juce_test(PlainDelayViewTests Tests/ViewTests.cpp ${DELAY_SOURCES} LIBS delay_dsp)
add_test(NAME PlainDelayViewTests COMMAND PlainDelayViewTests)
infraeqnc_all_tests(PlainDelay PlainDelayTests PlainDelayHostTests PlainDelayViewTests)
