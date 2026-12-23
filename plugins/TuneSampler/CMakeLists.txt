project(TuneSampler VERSION 0.1.0 LANGUAGES C CXX)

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
    GIT_SHALLOW    FALSE
    PATCH_COMMAND  ${CMAKE_COMMAND} -P "${CMAKE_SOURCE_DIR}/cmake/PatchSfizz.cmake")
FetchContent_MakeAvailable(sfizz)

juce_add_plugin(TuneSampler
    COMPANY_NAME                "infraeqnc"
    PLUGIN_MANUFACTURER_CODE    Nfrq
    PLUGIN_CODE                 Smpl
    FORMATS                     VST3
    PRODUCT_NAME                "TuneSampler"
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Instrument Sampler
    COPY_PLUGIN_AFTER_BUILD     FALSE)   # packaged as a zip instead (see vst3_package below)

set(SAMPLER_SOURCES
    Source/PluginProcessor.cpp
    Source/Player.cpp
    Source/PluginEditor.cpp
    Source/Library.cpp
    Source/SoundFont.cpp
    Source/KeyMap.cpp
    Source/AriaBank.cpp
    Source/Formats.cpp
    Source/Tuning.cpp
    Source/TuningPanel.cpp
    Source/InstrumentUi.cpp
    Source/InstrumentScreen.cpp
    Source/Effects.cpp)
target_sources(TuneSampler PRIVATE ${SAMPLER_SOURCES})

target_include_directories(TuneSampler PRIVATE "${CMAKE_SOURCE_DIR}/shared")

include("${CMAKE_SOURCE_DIR}/cmake/SfizzNotices.cmake")
sfizz_notices(SFIZZ_NOTICES "${sfizz_SOURCE_DIR}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/sfizz-notices.txt" "${SFIZZ_NOTICES}")
vst3_package(TuneSampler DEST "${VST3_ZIP_DIR}" SNAPSHOTS "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Snapshots" NOTICES "${CMAKE_CURRENT_BINARY_DIR}/sfizz-notices.txt")

target_compile_definitions(TuneSampler PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_FLAC=0          # sfizz reads the instruments' audio files, not JUCE
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(TuneSampler
    PRIVATE
        sfizz::sfizz
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offscreen snapshot tool for the VST3 snapshot images (not built by default)
juce_add_console_app(TuneSamplerShot PRODUCT_NAME "TuneSamplerShot")
set_target_properties(TuneSamplerShot PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(TuneSamplerShot PRIVATE Tests/Snapshot.cpp ${SAMPLER_SOURCES})
target_compile_definitions(TuneSamplerShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(TuneSamplerShot PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(TuneSamplerShot PRIVATE sfizz::sfizz juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

# Offline render of an instrument into a WAV file, for listening and measuring (not built by default)
juce_add_console_app(TuneSamplerRender PRODUCT_NAME "TuneSamplerRender")
set_target_properties(TuneSamplerRender PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(TuneSamplerRender PRIVATE Tests/Render.cpp ${SAMPLER_SOURCES})
target_compile_definitions(TuneSamplerRender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_FLAC=1)
target_include_directories(TuneSamplerRender PRIVATE "${CMAKE_SOURCE_DIR}/shared")
target_link_libraries(TuneSamplerRender PRIVATE sfizz::sfizz juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

# What a host sees: latency before prepareToPlay, reset, saved state
# (an instrument plays only what it is given: Tests/HostSetup.cpp loads a small SFZ for them)
infraeqnc_host_tests(TuneSampler ${SAMPLER_SOURCES} Tests/HostSetup.cpp LIBS sfizz::sfizz)
target_compile_definitions(TuneSamplerHostTests PRIVATE INFRAEQNC_HOST_SETUP=1)
# The plugin's own controls around sfizz (Transpose, Velocity, Pan, Width)
infraeqnc_juce_test(TuneSamplerTests Tests/ProcessorTests.cpp Tests/HostSetup.cpp ${SAMPLER_SOURCES}
                    LIBS sfizz::sfizz)
add_test(NAME TuneSamplerTests COMMAND TuneSamplerTests)
infraeqnc_all_tests(TuneSampler TuneSamplerTests TuneSamplerHostTests)
