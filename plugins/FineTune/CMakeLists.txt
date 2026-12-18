project(FineTune VERSION 0.1.1 LANGUAGES C CXX)

juce_add_plugin(FineTune
    COMPANY_NAME                "infraeqnc"
    PLUGIN_MANUFACTURER_CODE    Nfrq
    PLUGIN_CODE                 Fntn
    FORMATS                     VST3
    PRODUCT_NAME                "FineTune"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Fx Pitch Shift
    COPY_PLUGIN_AFTER_BUILD     FALSE)   # packaged as a zip instead (see vst3_package below)

target_sources(FineTune PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(FineTune PRIVATE "${CMAKE_SOURCE_DIR}/shared")

vst3_package(FineTune DEST "${VST3_ZIP_DIR}" SNAPSHOTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Snapshots")

target_compile_definitions(FineTune PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_FLAC=0          # the plugins read no audio files
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(FineTune
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offscreen screenshot tool for checking the editor layout (not built by default)
juce_add_console_app(FineTuneShot PRODUCT_NAME "FineTuneShot")
set_target_properties(FineTuneShot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(FineTuneShot PRIVATE Tests/Snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(FineTuneShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(FineTuneShot PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(FineTuneShot PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)

add_executable(FineTuneTests Tests/DspTests.cpp)
target_include_directories(FineTuneTests PRIVATE Source)
add_test(NAME FineTuneTests COMMAND FineTuneTests)

# Saved state, including state from before Division became a plain number
juce_add_console_app(FineTuneStateTests PRODUCT_NAME "FineTuneStateTests")
target_sources(FineTuneStateTests PRIVATE Tests/StateTests.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(FineTuneStateTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(FineTuneStateTests PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(FineTuneStateTests PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_test(NAME FineTuneStateTests COMMAND FineTuneStateTests)

# What a host sees: latency before prepareToPlay, reset, saved state
infraeqnc_host_tests(FineTune Source/PluginProcessor.cpp Source/PluginEditor.cpp)
