# Native builds of the demo wrappers, for check.mjs.  No JUCE needed:
#   cmake -S wasm/equiv -B build-equiv && cmake --build build-equiv --config Release
cmake_minimum_required (VERSION 3.24)
project (DemoEquivalence LANGUAGES CXX)

set (CMAKE_CXX_STANDARD 17)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options ($<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

# Same list as wasm/build.sh: <wrapper name> <plugin folder>
set (DEMOS widechorus WideChorus finetune FineTune relativecomp RelativeComp spacepan SpacePan cleardrive ClearDrive plainreverb PlainReverb plaindelay PlainDelay plaineq PlainEQ)

list (LENGTH DEMOS count)
math (EXPR last "${count} - 1")
foreach (i RANGE 0 ${last} 2)
    math (EXPR j "${i} + 1")
    list (GET DEMOS ${i} name)
    list (GET DEMOS ${j} plugin)
    add_executable (equiv-${name} native.cpp)
    target_include_directories (equiv-${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/.." "${CMAKE_CURRENT_SOURCE_DIR}/../../plugins/${plugin}/Source" "${CMAKE_CURRENT_SOURCE_DIR}/../../plugins/${plugin}/Source/dsp")
    # A wrapper that exports plug_key takes a sidechain (buffers 4 and 5)
    file (READ "${CMAKE_CURRENT_SOURCE_DIR}/../${name}.cpp" source)
    string (FIND "${source}" "plug_key" hasKey)
    if (hasKey GREATER -1)
        set (key 1)
    else ()
        set (key 0)
    endif ()
    target_compile_definitions (equiv-${name} PRIVATE "PLUG_WRAPPER=\"${name}.cpp\"" PLUG_HAS_KEY=${key})
endforeach ()
# PlainReverb's Room uses SpacePan's reflections
target_include_directories (equiv-plainreverb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../plugins/SpacePan/Source/dsp")
