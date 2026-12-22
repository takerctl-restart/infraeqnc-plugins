# Packages a JUCE VST3 bundle as a single zip after each build.
#
#   include(cmake/Vst3Package.cmake)
#   vst3_package(<juce plugin target> DEST <folder for the zip> [SNAPSHOTS <folder with *_snapshot*.png>]
#                [NOTICES <file with further licences>])
#
# Next to the bundle the zip holds README.txt (from dist/README.txt, with the product name, version and source tag
# filled in), COPYING.txt (the GNU AGPLv3, the licence the plugin is distributed under, as it is built with JUCE
# under that licence), LICENSE.txt (the MIT licence of this repository's own code) and THIRD_PARTY_NOTICES.txt
# (dist/THIRD_PARTY_NOTICES.txt followed by the licences of the JUCE parts compiled in and the VST 3 SDK, read
# from the JUCE checkout so they always match it).
#
# The bundle itself stays in the build tree. Snapshot images (named <ClassID>_snapshot.png and
# <ClassID>_snapshot_2.0x.png per the VST3 spec) are copied to Contents/Resources/Snapshots first.
# Use with VST3_AUTO_MANIFEST left on (moduleinfo.json) and COPY_PLUGIN_AFTER_BUILD off.

if(CMAKE_SCRIPT_MODE_FILE)
    # ---- build-time step: -DBUNDLE=<.../X.vst3> -DZIP=<.../X-<version>.zip> [-DSNAPSHOTS=<dir>] ----
    file(REAL_PATH "${BUNDLE}" BUNDLE)
    if(STEP STREQUAL "snapshots")
        # Runs before link, so JUCE's moduleinfo.json step (after link) lists the images
        file(REMOVE_RECURSE "${BUNDLE}/Contents/Resources/Snapshots")
        if(SNAPSHOTS AND EXISTS "${SNAPSHOTS}")
            file(GLOB shots "${SNAPSHOTS}/*.png")
            if(shots)
                file(MAKE_DIRECTORY "${BUNDLE}/Contents/Resources/Snapshots")
                file(COPY ${shots} DESTINATION "${BUNDLE}/Contents/Resources/Snapshots")
            endif()
        endif()
        return()
    endif()
    get_filename_component(parent "${BUNDLE}" DIRECTORY)
    get_filename_component(name "${BUNDLE}" NAME)
    get_filename_component(zipDir "${ZIP}" DIRECTORY)
    file(MAKE_DIRECTORY "${zipDir}")
    file(REMOVE "${ZIP}")
    # Text files that travel with the bundle (EXTRAS is a |-separated list of files)
    set(extraNames "")
    if(EXTRAS)
        string(REPLACE "|" ";" extras "${EXTRAS}")
        foreach(f IN LISTS extras)
            get_filename_component(fn "${f}" NAME)
            file(COPY_FILE "${f}" "${parent}/${fn}")
            list(APPEND extraNames "${fn}")
        endforeach()
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${ZIP}" --format=zip "${name}" ${extraNames}
                    WORKING_DIRECTORY "${parent}" RESULT_VARIABLE rv)
    if(rv)
        message(FATAL_ERROR "Zipping ${name} failed")
    endif()
    message(STATUS "Packaged ${ZIP}")
    return()
endif()

set(_VST3_PACKAGE_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(vst3_package target)
    cmake_parse_arguments(A "" "DEST;SNAPSHOTS;NOTICES" "" ${ARGN})
    get_target_property(product ${target} JUCE_PRODUCT_NAME)
    set(distDir "${CMAKE_CURRENT_BINARY_DIR}/dist-files")
    set(PRODUCT "${product}")
    set(VERSION "${PROJECT_VERSION}")
    string(TOLOWER "${product}" slug)
    set(TAG "${slug}-v${PROJECT_VERSION}")   # the release tag (see .github/workflows/release.yml)
    set(JUCE_VERSION "${JUCE_TAG}")
    configure_file("${_VST3_PACKAGE_DIR}/dist/README.txt" "${distDir}/README.txt" @ONLY NEWLINE_STYLE CRLF)
    configure_file("${_VST3_PACKAGE_DIR}/dist/COPYING-AGPL-3.0.txt" "${distDir}/COPYING.txt" COPYONLY)
    configure_file("${_VST3_PACKAGE_DIR}/../LICENSE" "${distDir}/LICENSE.txt" COPYONLY)

    # Licences of what JUCE compiles into the plugin (see JUCE's LICENSE.md; FLAC and Ogg Vorbis are turned off)
    file(READ "${_VST3_PACKAGE_DIR}/dist/THIRD_PARTY_NOTICES.txt" notices)
    set(m "${juce_SOURCE_DIR}/modules")
    foreach(part
            "VST 3 SDK|juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt"
            "zlib|juce_core/zip/zlib/README"
            "libpng|juce_graphics/image_formats/pnglib/LICENSE"
            "Independent JPEG Group's jpeglib|juce_graphics/image_formats/jpglib/README"
            "HarfBuzz|juce_graphics/fonts/harfbuzz/COPYING"
            "SheenBidi|juce_graphics/unicode/sheenbidi/LICENSE")
        string(REPLACE "|" ";" part "${part}")
        list(GET part 0 title)
        list(GET part 1 path)
        if(NOT EXISTS "${m}/${path}")
            message(FATAL_ERROR "Licence file not found in JUCE: ${path}")
        endif()
        file(READ "${m}/${path}" text)
        string(APPEND notices "\n\n==============================================================================\n${title}\n==============================================================================\n\n${text}")
    endforeach()
    if(A_NOTICES)
        file(READ "${A_NOTICES}" more)
        string(APPEND notices "${more}")
    endif()
    file(WRITE "${distDir}/THIRD_PARTY_NOTICES.txt" "${notices}")
    set(extras "${distDir}/README.txt|${distDir}/COPYING.txt|${distDir}/LICENSE.txt|${distDir}/THIRD_PARTY_NOTICES.txt")
    set(bundle "$<TARGET_FILE_DIR:${target}_VST3>/../..")
    add_custom_command(TARGET ${target}_VST3 PRE_LINK
        COMMAND "${CMAKE_COMMAND}" -DSTEP=snapshots "-DBUNDLE=${bundle}" "-DSNAPSHOTS=${A_SNAPSHOTS}"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
        VERBATIM)
    add_custom_command(TARGET ${target}_VST3 POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -DSTEP=zip "-DBUNDLE=${bundle}" "-DZIP=${A_DEST}/${product}-${PROJECT_VERSION}.zip" "-DEXTRAS=${extras}"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
        VERBATIM)
endfunction()
