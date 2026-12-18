project(WideChorus VERSION 0.1.1 LANGUAGES C CXX)

juce_add_plugin(WideChorus
    COMPANY_NAME                "infraeqnc"
    PLUGIN_MANUFACTURER_CODE    Nfrq
    PLUGIN_CODE                 Wdch
    FORMATS                     VST3
    PRODUCT_NAME                "WideChorus"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Fx Spatial Modulation
    COPY_PLUGIN_AFTER_BUILD     FALSE)   # packaged as a zip instead (see vst3_package below)

target_sources(WideChorus PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(WideChorus PRIVATE "${CMAKE_SOURCE_DIR}/shared")

vst3_package(WideChorus DEST "${VST3_ZIP_DIR}" SNAPSHOTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Snapshots")

target_compile_definitions(WideChorus PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_FLAC=0          # the plugins read no audio files
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(WideChorus
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offscreen snapshot tool for the VST3 snapshot images (not built by default)
juce_add_console_app(WideChorusShot PRODUCT_NAME "WideChorusShot")
set_target_properties(WideChorusShot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(WideChorusShot PRIVATE Tests/Snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(WideChorusShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(WideChorusShot PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(WideChorusShot PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)

# DSP tests (plain C++, no JUCE dependency)
add_executable(WideChorusTests Tests/DspTests.cpp)
target_include_directories(WideChorusTests PRIVATE Source)
# One process per sample rate, so they run side by side (testpar, ctest -j)
add_test(NAME WideChorusTestsLowRate COMMAND WideChorusTests 44100)
add_test(NAME WideChorusTestsBaseRate COMMAND WideChorusTests 48000)
add_test(NAME WideChorusTestsHighRate COMMAND WideChorusTests 96000)

# What a host sees: latency before prepareToPlay, reset, saved state
infraeqnc_host_tests(WideChorus Source/PluginProcessor.cpp Source/PluginEditor.cpp)
infraeqnc_all_tests(WideChorus WideChorusTests WideChorusHostTests)
