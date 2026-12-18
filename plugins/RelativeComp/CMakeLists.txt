project(RelativeComp VERSION 0.1.1 LANGUAGES C CXX)

juce_add_plugin(RelativeComp
    COMPANY_NAME                "infraeqnc"
    PLUGIN_MANUFACTURER_CODE    Nfrq
    PLUGIN_CODE                 Rlcp
    FORMATS                     VST3
    PRODUCT_NAME                "RelativeComp"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Fx Dynamics
    COPY_PLUGIN_AFTER_BUILD     FALSE)   # packaged as a zip instead (see vst3_package below)

target_sources(RelativeComp PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(RelativeComp PRIVATE "${CMAKE_SOURCE_DIR}/shared")

vst3_package(RelativeComp DEST "${VST3_ZIP_DIR}" SNAPSHOTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Snapshots")

target_compile_definitions(RelativeComp PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_FLAC=0          # the plugins read no audio files
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(RelativeComp
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offscreen screenshot tool for checking the editor layout (not built by default)
juce_add_console_app(RelativeCompShot PRODUCT_NAME "RelativeCompShot")
set_target_properties(RelativeCompShot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(RelativeCompShot PRIVATE Tests/Snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(RelativeCompShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(RelativeCompShot PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(RelativeCompShot PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

add_executable(RelativeCompTests Tests/DspTests.cpp)
target_include_directories(RelativeCompTests PRIVATE Source)
add_test(NAME RelativeCompTests COMMAND RelativeCompTests)

# What a host sees: latency before prepareToPlay, reset, saved state
infraeqnc_host_tests(RelativeComp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
infraeqnc_all_tests(RelativeComp RelativeCompTests RelativeCompHostTests)
