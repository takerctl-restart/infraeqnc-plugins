project(Sampler VERSION 0.1.0 LANGUAGES C CXX)

# The sound engine: sfizz (BSD-2-Clause), which plays SFZ instruments and has Scala tunings built in.
# Pinned to the release tag's commit, so a moved tag cannot change what gets built; change both together.
# Only the static library is built: no JACK client, renderer, tests or shared library.
set(SFIZZ_TAG 1.2.3)
set(SFIZZ_COMMIT 4e70dc0bef53b41f2853ed46e26f5911114c92d0)
set(SFIZZ_JACK OFF CACHE BOOL "" FORCE)
set(SFIZZ_RENDER OFF CACHE BOOL "" FORCE)
set(SFIZZ_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(SFIZZ_TESTS OFF CACHE BOOL "" FORCE)
set(SFIZZ_DEMOS OFF CACHE BOOL "" FORCE)
set(SFIZZ_DEVTOOLS OFF CACHE BOOL "" FORCE)
set(SFIZZ_SHARED OFF CACHE BOOL "" FORCE)
set(SFIZZ_USE_SNDFILE OFF CACHE BOOL "" FORCE)   # dr_libs (MIT-0) decodes the audio files
FetchContent_Declare(sfizz
    GIT_REPOSITORY https://github.com/sfztools/sfizz.git
    GIT_TAG        ${SFIZZ_COMMIT}
    GIT_SHALLOW    FALSE)
FetchContent_MakeAvailable(sfizz)

juce_add_plugin(Sampler
    COMPANY_NAME                "infraeqnc"
    PLUGIN_MANUFACTURER_CODE    Nfrq
    PLUGIN_CODE                 Smpl
    FORMATS                     VST3
    PRODUCT_NAME                "Sampler"
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Instrument Sampler
    COPY_PLUGIN_AFTER_BUILD     FALSE)   # packaged as a zip instead (see vst3_package below)

target_sources(Sampler PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Library.cpp
    Source/SoundFont.cpp
    Source/KeyMap.cpp
    Source/Formats.cpp
    Source/Tuning.cpp
    Source/TuningPanel.cpp)

target_include_directories(Sampler PRIVATE "${CMAKE_SOURCE_DIR}/shared")

vst3_package(Sampler DEST "${VST3_ZIP_DIR}")

target_compile_definitions(Sampler PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_FLAC=0          # sfizz reads the instruments' audio files, not JUCE
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Sampler
    PRIVATE
        sfizz::sfizz
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offscreen snapshot tool for the VST3 snapshot images (not built by default)
juce_add_console_app(SamplerShot PRODUCT_NAME "SamplerShot")
set_target_properties(SamplerShot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(SamplerShot PRIVATE Tests/Snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Library.cpp Source/SoundFont.cpp Source/KeyMap.cpp Source/Formats.cpp Source/Tuning.cpp Source/TuningPanel.cpp)
target_compile_definitions(SamplerShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(SamplerShot PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(SamplerShot PRIVATE sfizz::sfizz juce::juce_audio_utils juce::juce_recommended_config_flags)

# Offline render of an instrument into a WAV file, for listening and measuring (not built by default)
juce_add_console_app(SamplerRender PRODUCT_NAME "SamplerRender")
set_target_properties(SamplerRender PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(SamplerRender PRIVATE Tests/Render.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Library.cpp Source/SoundFont.cpp Source/KeyMap.cpp Source/Formats.cpp Source/Tuning.cpp Source/TuningPanel.cpp)
target_compile_definitions(SamplerRender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(SamplerRender PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(SamplerRender PRIVATE sfizz::sfizz juce::juce_audio_utils juce::juce_recommended_config_flags)

# What a host sees: latency before prepareToPlay, reset, saved state
# (an instrument plays only what it is given: Tests/HostSetup.cpp loads a small SFZ for them)
infraeqnc_host_tests(Sampler Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Library.cpp Source/SoundFont.cpp Source/KeyMap.cpp Source/Formats.cpp Source/Tuning.cpp Source/TuningPanel.cpp Tests/HostSetup.cpp LIBS sfizz::sfizz)
target_compile_definitions(SamplerHostTests PRIVATE INFRAEQNC_HOST_SETUP=1)
# The sampler's own controls around sfizz (Transpose, Velocity, Pan, Width)
infraeqnc_juce_test(SamplerTests Tests/ProcessorTests.cpp Tests/HostSetup.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Library.cpp Source/SoundFont.cpp Source/KeyMap.cpp Source/Formats.cpp Source/Tuning.cpp Source/TuningPanel.cpp
                    LIBS sfizz::sfizz)
add_test(NAME SamplerTests COMMAND SamplerTests)
infraeqnc_all_tests(Sampler SamplerTests SamplerHostTests)
