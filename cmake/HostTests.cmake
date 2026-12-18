# JUCE compiled once for every test program that needs it. Each juce_add_console_app would compile the JUCE
# modules again; with several test programs that was most of the build time.
add_library(infraeqnc_juce_tests STATIC)
target_link_libraries(infraeqnc_juce_tests
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags)
target_compile_definitions(infraeqnc_juce_tests PUBLIC
    JUCE_STANDALONE_APPLICATION=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_FLAC=0 JUCE_USE_OGGVORBIS=0)
# The modules are a few large files in one target: compile them side by side (MSBuild otherwise goes one by one)
if(MSVC)
    target_compile_options(infraeqnc_juce_tests PRIVATE /MP)
endif()
# Consumers see the modules' headers and settings without compiling the modules again
target_include_directories(infraeqnc_juce_tests INTERFACE $<TARGET_PROPERTY:infraeqnc_juce_tests,INCLUDE_DIRECTORIES>)
target_compile_definitions(infraeqnc_juce_tests INTERFACE $<TARGET_PROPERTY:infraeqnc_juce_tests,COMPILE_DEFINITIONS>)

# A test program that uses JUCE: infraeqnc_juce_test(<target> <sources...> [LIBS <libraries...>])
function(infraeqnc_juce_test target)
    cmake_parse_arguments(ARG "" "" "LIBS" ${ARGN})
    add_executable(${target} ${ARG_UNPARSED_ARGUMENTS})
    target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/shared" "${CMAKE_CURRENT_SOURCE_DIR}/Source")
    target_link_libraries(${target} PRIVATE infraeqnc_juce_tests ${ARG_LIBS})
endfunction()

# <Name>HostTests: shared/Tests/HostTests.cpp built against one plugin's processor (latency, reset, saved state).
# infraeqnc_host_tests(<Name> <plugin sources...> [LIBS <libraries...>])
function(infraeqnc_host_tests name)
    infraeqnc_juce_test(${name}HostTests "${CMAKE_SOURCE_DIR}/shared/Tests/HostTests.cpp" ${ARGN})
    add_test(NAME ${name}HostTests COMMAND ${name}HostTests)
endfunction()

# <Name>AllTests: builds the plugin's test programs, and AllTests builds every plugin's.
# infraeqnc_all_tests(<Name> <test targets...>)
function(infraeqnc_all_tests name)
    add_custom_target(${name}AllTests)
    add_dependencies(${name}AllTests ${ARGN})
    add_dependencies(AllTests ${name}AllTests)
endfunction()
