project(ClearDrive VERSION 0.1.0 LANGUAGES C CXX)

# DSP core, free of JUCE so the tests build in seconds
add_library(drive_dsp STATIC Source/dsp/DriveEngine.cpp)
target_include_directories(drive_dsp PUBLIC Source/dsp)
if(MSVC)
    target_compile_options(drive_dsp PRIVATE /W4 /O2)
endif()

juce_add_plugin(ClearDrive
    COMPANY_NAME                "infraeqnc"
    PLUGIN_MANUFACTURER_CODE    Nfrq
    PLUGIN_CODE                 ClDr
    FORMATS                     VST3
    PRODUCT_NAME                "ClearDrive"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Fx Distortion
    COPY_PLUGIN_AFTER_BUILD     FALSE)   # packaged as a zip instead (see vst3_package below)

target_sources(ClearDrive PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/PresetManager.cpp)

target_include_directories(ClearDrive PRIVATE "${CMAKE_SOURCE_DIR}/shared")

vst3_package(ClearDrive DEST "${VST3_ZIP_DIR}" SNAPSHOTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Snapshots")

target_compile_definitions(ClearDrive PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_FLAC=0          # the plugins read no audio files
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(ClearDrive
    PRIVATE
        drive_dsp
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# DSP tests. With --render <folder> they also write listening examples as WAV files
add_executable(ClearDriveTests Tests/DspTests.cpp)
target_link_libraries(ClearDriveTests PRIVATE drive_dsp)
# The slow tests run as their own processes, so they run side by side (testpar, ctest -j);
# the last entry runs every other test, so a new one is never left out
add_test(NAME ClearDriveTestsStereo COMMAND ClearDriveTests StereoInPlaceAndRates)
add_test(NAME ClearDriveTestsGate COMMAND ClearDriveTests Width Gate)
add_test(NAME ClearDriveTestsTone COMMAND ClearDriveTests Fizz Lead Imd)
add_test(NAME ClearDriveTestsRest COMMAND ClearDriveTests --except StereoInPlaceAndRates Width Gate Fizz Lead Imd)

# Offscreen screenshot tool for checking the editor layout (not built by default)
juce_add_console_app(ClearDriveShot PRODUCT_NAME "ClearDriveShot")
set_target_properties(ClearDriveShot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(ClearDriveShot PRIVATE Tests/Snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/PresetManager.cpp)
target_compile_definitions(ClearDriveShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(ClearDriveShot PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(ClearDriveShot PRIVATE drive_dsp juce::juce_audio_utils juce::juce_recommended_config_flags)

# What a host sees: latency before prepareToPlay, reset, saved state
infraeqnc_host_tests(ClearDrive Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/PresetManager.cpp LIBS drive_dsp)
infraeqnc_all_tests(ClearDrive ClearDriveTests ClearDriveHostTests)
