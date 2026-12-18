project(SpacePan VERSION 0.1.0 LANGUAGES C CXX)

# DSP core, free of JUCE so the tests build in seconds
add_library(space_dsp STATIC Source/dsp/SpatialEngine.cpp Source/dsp/FdnReverb.cpp)
target_include_directories(space_dsp PUBLIC Source/dsp)
if(MSVC)
    # /fp:fast: the engine runs many filters per sample and does not rely on NaN or Inf checks (no isfinite);
    # the demo's WebAssembly build of the same code still matches it within the equivalence check's limit
    target_compile_options(space_dsp PRIVATE /W4 /fp:fast)
endif()

juce_add_plugin(SpacePan
    COMPANY_NAME                "infraeqnc"
    PLUGIN_MANUFACTURER_CODE    Nfrq
    PLUGIN_CODE                 SpPn
    FORMATS                     VST3
    PRODUCT_NAME                "SpacePan"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Fx Spatial Reverb
    COPY_PLUGIN_AFTER_BUILD     FALSE)   # packaged as a zip instead (see vst3_package below)

target_sources(SpacePan PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(SpacePan PRIVATE "${CMAKE_SOURCE_DIR}/shared")

vst3_package(SpacePan DEST "${VST3_ZIP_DIR}" SNAPSHOTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Snapshots")

target_compile_definitions(SpacePan PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_FLAC=0          # the plugins read no audio files
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SpacePan
    PRIVATE
        space_dsp
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# DSP tests. With --render <folder> they also write listening examples as WAV files
add_executable(SpacePanTests Tests/DspTests.cpp)
target_link_libraries(SpacePanTests PRIVATE space_dsp)
# The slow test runs as its own process, so it runs side by side with the rest (testpar, ctest -j);
# the last entry runs every other test, so a new one is never left out
add_test(NAME SpacePanTestsReverb COMMAND SpacePanTests LateReverb)
add_test(NAME SpacePanTestsRest COMMAND SpacePanTests --except LateReverb)

# Offscreen screenshot tool for checking the editor layout (not built by default)
juce_add_console_app(SpacePanShot PRODUCT_NAME "SpacePanShot")
set_target_properties(SpacePanShot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(SpacePanShot PRIVATE Tests/Snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(SpacePanShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(SpacePanShot PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(SpacePanShot PRIVATE space_dsp juce::juce_audio_utils juce::juce_recommended_config_flags)

# What a host sees: latency before prepareToPlay, reset, saved state
infraeqnc_host_tests(SpacePan Source/PluginProcessor.cpp Source/PluginEditor.cpp LIBS space_dsp)
infraeqnc_all_tests(SpacePan SpacePanTests SpacePanHostTests)
