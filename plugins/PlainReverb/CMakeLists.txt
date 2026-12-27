project(PlainReverb VERSION 0.1.0 LANGUAGES C CXX)

# DSP core, free of JUCE: the plugin, the demo page and the tests build the same code
add_library(reverb_dsp STATIC Source/dsp/ReverbEngine.cpp)
target_include_directories(reverb_dsp PUBLIC Source/dsp)
# Room hears its first reflections the way SpacePan does: the same image sources and head model
target_link_libraries(reverb_dsp PUBLIC space_dsp)
if(MSVC)
    target_compile_options(reverb_dsp PRIVATE /W4 /fp:fast)
endif()

juce_add_plugin(PlainReverb
    COMPANY_NAME                "infraeqnc"
    PLUGIN_MANUFACTURER_CODE    Nfrq
    PLUGIN_CODE                 Rvrb
    FORMATS                     VST3
    PRODUCT_NAME                "PlainReverb"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Fx Reverb
    COPY_PLUGIN_AFTER_BUILD     FALSE)   # packaged as a zip instead (see vst3_package below)

set(REVERB_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ReverbView.cpp)
target_sources(PlainReverb PRIVATE ${REVERB_SOURCES})
target_include_directories(PlainReverb PRIVATE "${CMAKE_SOURCE_DIR}/shared")

vst3_package(PlainReverb DEST "${VST3_ZIP_DIR}" SNAPSHOTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Snapshots")

target_compile_definitions(PlainReverb PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_FLAC=0          # the plugins read no audio files
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(PlainReverb
    PRIVATE
        reverb_dsp
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# DSP tests. --measure prints the figures behind them, --render writes listening examples
add_executable(PlainReverbTests Tests/DspTests.cpp)
target_link_libraries(PlainReverbTests PRIVATE reverb_dsp)
# The slow tests run as their own processes, side by side; the last entry runs every other test, so a new one is never left out
add_test(NAME PlainReverbTestsLongest COMMAND PlainReverbTests Longest)
add_test(NAME PlainReverbTestsFreeze COMMAND PlainReverbTests FreezeHolds FreezeLetsGo)
add_test(NAME PlainReverbTestsLevels COMMAND PlainReverbTests Levels)
add_test(NAME PlainReverbTestsRest COMMAND PlainReverbTests --except Longest FreezeHolds FreezeLetsGo Levels)

# Offscreen screenshot tool for checking the editor layout (not built by default)
juce_add_console_app(PlainReverbShot PRODUCT_NAME "PlainReverbShot")
set_target_properties(PlainReverbShot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(PlainReverbShot PRIVATE Tests/Snapshot.cpp ${REVERB_SOURCES})
target_compile_definitions(PlainReverbShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(PlainReverbShot PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(PlainReverbShot PRIVATE reverb_dsp juce::juce_audio_utils juce::juce_recommended_config_flags)

# What a host sees: latency before prepareToPlay, reset, saved state
infraeqnc_host_tests(PlainReverb ${REVERB_SOURCES} LIBS reverb_dsp)
# Dragging in the picture, presets, the synced pre-delay
infraeqnc_juce_test(PlainReverbViewTests Tests/ViewTests.cpp ${REVERB_SOURCES} LIBS reverb_dsp)
add_test(NAME PlainReverbViewTests COMMAND PlainReverbViewTests)
infraeqnc_all_tests(PlainReverb PlainReverbTests PlainReverbHostTests PlainReverbViewTests)
