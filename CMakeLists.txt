cmake_minimum_required(VERSION 3.24)
project(AudioPlugins LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Sources contain non-ASCII comments; read them as UTF-8 on MSVC (Japanese Windows defaults to CP932)
add_compile_options($<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

# Link the C++ runtime statically so the plugins load on PCs with an older
# Visual C++ Redistributable (or none). Must be set before any target exists.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# One JUCE checkout for every plugin. JUCE is used under the AGPLv3; the zips name this version as part of
# the corresponding source (cmake/Vst3Package.cmake).
# The checkout is pinned to the tag's commit, so a moved tag cannot change what gets built; change both together.
set(JUCE_TAG 8.0.15)
set(JUCE_COMMIT 91ad83ae34a81e0833b1a2b0866f54846370ae53)
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ${JUCE_COMMIT})
FetchContent_MakeAvailable(JUCE)

# Each plugin is packaged as <Name>-<version>.zip into this folder after it builds
set(VST3_ZIP_DIR "${CMAKE_BINARY_DIR}/dist" CACHE PATH "Where the packaged VST3 zips go")
include(cmake/Vst3Package.cmake)
include(cmake/HostTests.cmake)

enable_testing()

add_subdirectory(plugins/WideChorus)
add_subdirectory(plugins/RelativeComp)
add_subdirectory(plugins/FineTune)
add_subdirectory(plugins/SpacePan)
add_subdirectory(plugins/ClearDrive)

# Shared code: typing a value (shared/infraeqnc/ValueEntry.h), checked against the same cases as the demo's JavaScript
juce_add_console_app(ValueEntryTests PRODUCT_NAME "ValueEntryTests" VERSION 1.0.0)
target_sources(ValueEntryTests PRIVATE shared/Tests/ValueEntryTests.cpp)
target_include_directories(ValueEntryTests PRIVATE shared)
target_compile_definitions(ValueEntryTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ValueEntryTests PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
add_test(NAME ValueEntryTests COMMAND ValueEntryTests "${CMAKE_CURRENT_SOURCE_DIR}/shared/Tests/value-text-cases.json")
