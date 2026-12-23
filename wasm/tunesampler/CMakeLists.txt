# TuneSampler for the demo page: the plugin's own sources (reading instruments, tunings, playing) over sfizz, as
# WebAssembly. Built by wasm/build.sh:
#   emcmake cmake -S wasm/tunesampler -B build-wasm && cmake --build build-wasm
# writes tunesampler.js and tunesampler.wasm into site/tunesampler.
cmake_minimum_required(VERSION 3.24)
project(TuneSamplerDemo C CXX)
if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "Configure with Emscripten (see wasm/build.sh)")
endif()
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)   # some of sfizz's parts ask for less than CMake still accepts

set(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(PLUGIN "${REPO}/plugins/TuneSampler/Source")

# The same versions as the plugin: read from the files that pin them
function(pinned file name out)
    file(STRINGS "${file}" line REGEX "^set\\(${name} ")
    string(REGEX REPLACE "^set\\(${name} ([0-9a-f]+)\\).*" "\\1" value "${line}")
    if(NOT value MATCHES "^[0-9a-f]+$")
        message(FATAL_ERROR "no ${name} in ${file}")
    endif()
    set(${out} "${value}" PARENT_SCOPE)
endfunction()
pinned("${REPO}/CMakeLists.txt" JUCE_COMMIT JUCE_COMMIT)
pinned("${REPO}/plugins/TuneSampler/CMakeLists.txt" SFIZZ_COMMIT SFIZZ_COMMIT)

# The two warnings come from sfizz's own parts, written for older compilers
add_compile_options(-msimd128 -Wno-deprecated-builtins -Wno-missing-template-arg-list-after-template-kw)
foreach(o JACK RENDER BENCHMARKS TESTS DEMOS DEVTOOLS SHARED USE_SNDFILE)
    set(SFIZZ_${o} OFF CACHE BOOL "" FORCE)
endforeach()
include(FetchContent)
FetchContent_Declare(sfizz
    GIT_REPOSITORY https://github.com/sfztools/sfizz.git
    GIT_TAG        ${SFIZZ_COMMIT}
    PATCH_COMMAND  ${CMAKE_COMMAND} -DWHAT=sfizz -P "${CMAKE_CURRENT_SOURCE_DIR}/patch.cmake"
    EXCLUDE_FROM_ALL)
# Its modules are compiled below; JUCE's own CMake files are for native plugins
FetchContent_Declare(juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ${JUCE_COMMIT}
    PATCH_COMMAND  ${CMAKE_COMMAND} -DWHAT=juce -P "${CMAKE_CURRENT_SOURCE_DIR}/patch.cmake"
    SOURCE_SUBDIR  none)
FetchContent_MakeAvailable(sfizz juce)

add_library(juce STATIC juce_core_wasm.cpp)
foreach(m events data_structures audio_basics dsp graphics)
    target_sources(juce PRIVATE "${juce_SOURCE_DIR}/modules/juce_${m}/juce_${m}.cpp")
endforeach()
target_include_directories(juce SYSTEM PUBLIC "${juce_SOURCE_DIR}/modules")
target_compile_definitions(juce PUBLIC NDEBUG=1 JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 JUCE_STANDALONE_APPLICATION=0
    JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0
    JUCE_LITTLE_ENDIAN=1)   # JUCE does not say so for WebAssembly, and would write numbers the wrong way round
target_compile_options(juce PRIVATE -w)

add_executable(tunesampler tunesampler.cpp
    "${PLUGIN}/Player.cpp" "${PLUGIN}/Library.cpp" "${PLUGIN}/SoundFont.cpp" "${PLUGIN}/KeyMap.cpp" "${PLUGIN}/AriaBank.cpp"
    "${PLUGIN}/Formats.cpp" "${PLUGIN}/Tuning.cpp" "${PLUGIN}/InstrumentUi.cpp" "${PLUGIN}/Effects.cpp")
target_include_directories(tunesampler PRIVATE "${PLUGIN}" "${REPO}/shared")
target_link_libraries(tunesampler PRIVATE sfizz::sfizz juce)
target_link_options(tunesampler PRIVATE -O3 -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createTuneSampler
    # "shell" beside "worker": the audio thread is neither a page nor a worker
    -sENVIRONMENT=web,worker,shell,node
    -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=32MB -sMAXIMUM_MEMORY=4GB -sSTACK_SIZE=1MB
    -sFORCE_FILESYSTEM=1 -sEXPORTED_RUNTIME_METHODS=FS,ccall,HEAPF32,UTF8ToString)
set_target_properties(tunesampler PROPERTIES SUFFIX ".js" RUNTIME_OUTPUT_DIRECTORY "${REPO}/site/tunesampler")

# What the page has to pass on with it
include("${REPO}/cmake/SfizzNotices.cmake")
sfizz_notices(notices "${sfizz_SOURCE_DIR}")
set(juceParts "")
foreach(part
        "zlib|juce_core/zip/zlib/README"
        "libpng|juce_graphics/image_formats/pnglib/LICENSE"
        "Independent JPEG Group's jpeglib|juce_graphics/image_formats/jpglib/README"
        "HarfBuzz|juce_graphics/fonts/harfbuzz/COPYING"
        "SheenBidi|juce_graphics/unicode/sheenbidi/LICENSE")
    string(REPLACE "|" ";" part "${part}")
    list(GET part 0 title)
    list(GET part 1 path)
    file(READ "${juce_SOURCE_DIR}/modules/${path}" text)
    string(APPEND juceParts "\n\n==============================================================================\n${title}, in JUCE\n==============================================================================\n\n${text}")
endforeach()
file(READ "${REPO}/cmake/dist/COPYING-AGPL-3.0.txt" agpl)
file(WRITE "${REPO}/site/tunesampler/licences.txt" "Third-party notices for tunesampler.wasm

tunesampler.wasm is the TuneSampler plugin's own code with sfizz and parts of JUCE 8 (https://juce.com). JUCE is used
under the GNU Affero General Public License v3 (https://www.gnu.org/licenses/agpl-3.0.html), so tunesampler.wasm is
under that licence too. Its source, and how it is built, is at https://github.com/takerctl-restart/infraeqnc-plugins
(wasm/tunesampler).
${notices}${juceParts}


==============================================================================
GNU Affero General Public License v3
==============================================================================

${agpl}")
