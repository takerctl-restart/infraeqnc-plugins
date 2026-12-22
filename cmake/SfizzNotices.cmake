# sfizz_notices(<out variable> <sfizz checkout>): the licences of sfizz and of what it compiles in, as text for a
# THIRD_PARTY_NOTICES.txt. Used for TuneSampler's zip and for its WebAssembly on the demo page.
function(sfizz_notices out dir)
    set(audio "external/st_audiofile/thirdparty")
    set(all "")
    foreach(part
            "sfizz|LICENSE"
            "Abseil|external/abseil-cpp/LICENSE"
            "atomic_queue|external/atomic_queue/LICENSE"
            "Cephes|external/cephes/LICENSE.txt"
            "ghc::filesystem|external/filesystem/LICENSE"
            "jsl|external/jsl/LICENSE.md"
            "SIMDe|external/simde/COPYING"
            "st_audiofile|external/st_audiofile/LICENSE.md"
            "dr_libs|${audio}/dr_libs/LICENSE"
            "libaiff|${audio}/libaiff/LICENSE"
            "stb_vorbis|${audio}/stb_vorbis/LICENSE"
            "WavPack|${audio}/wavpack/license.txt"
            "cpuid|src/external/cpuid/LICENSE.rst"
            "cpuid, platform|src/external/cpuid/platform/LICENSE.rst"
            "HIIR|src/external/hiir/license.txt"
            "KISS FFT|src/external/kiss_fft/COPYING"
            "pugixml|src/external/pugixml/LICENSE.md"
            "spline|src/external/spline/LICENSE"
            "Surge tuning library|src/external/tunings/LICENSE.md")
        string(REPLACE "|" ";" part "${part}")
        list(GET part 0 title)
        list(GET part 1 path)
        if(NOT EXISTS "${dir}/${path}")
            message(FATAL_ERROR "Licence file not found in sfizz: ${path}")
        endif()
        file(READ "${dir}/${path}" text)
        string(APPEND all "\n\n==============================================================================\n${title}\n==============================================================================\n\n${text}")
    endforeach()
    set(${out} "${all}" PARENT_SCOPE)
endfunction()
