# Checks that sfizz 1.2.3 lacks, made in the build's own checkout: an instrument from anywhere, damaged or made to do
# harm, must not take the host down with it or reach for another computer.
#   cmake -P PatchSfizz.cmake      (run in the checkout's folder)
include("${CMAKE_CURRENT_LIST_DIR}/ChangeText.cmake")

# An opcode's number (cc512, lfo70000_freq) is used as an index into tables of 512 and lists that grow to it
change(src/sfizz/Synth.cpp "void Synth::Impl::onParseFullBlock(const std::string& header, const std::vector<Opcode>& members)
{
" "void Synth::Impl::onParseFullBlock(const std::string& header, const std::vector<Opcode>& allMembers)
{
    std::vector<Opcode> members;
    members.reserve(allMembers.size());
    for (const Opcode& opcode : allMembers) {
        bool inRange = true;
        for (auto number : opcode.parameters)
            inRange = inRange && number < config::numCCs;
        if (inRange)
            members.push_back(opcode);
    }
")
# A playing position from an offset past the end, a loop shorter than one step or an endless pitch: kept in the sample
change(src/sfizz/Voice.cpp "    impl.sampleSize_ = impl.sampleEnd_- impl.sourcePosition_ - 1;"
       "    impl.sourcePosition_ = clamp(impl.sourcePosition_, 0, max(0, impl.sampleEnd_ - 1));
    impl.sampleSize_ = impl.sampleEnd_- impl.sourcePosition_ - 1;")
change(src/sfizz/Voice.cpp "        impl.sourcePosition_ = sampleOffset(region, midiState);"
       "        impl.sourcePosition_ = static_cast<int>(std::min<uint64_t>(sampleOffset(region, midiState), 0x7fffffff));")
change(src/sfizz/Voice.cpp "    // interpolation processing
    const int quality" "    const int lastFrame = max(0, int(source.getNumFrames()) - 1);
    for (size_t i = 0; i < numSamples; ++i) {
        (*indices)[i] = clamp((*indices)[i], 0, lastFrame);
        if (!((*coeffs)[i] >= 0.0f && (*coeffs)[i] < 1.0f))
            (*coeffs)[i] = 0.0f;
    }

    // interpolation processing
    const int quality")
# Windows signs in by itself to a server whose file is asked for (//server/share), so an instrument may not name one.
# trustedFolder() is the exception, for an SFZ the plugin has written itself about files that lie on a server.
change(src/sfizz/FilePool.cpp "bool sfz::FilePool::checkSample(std::string& filename) const noexcept
{
" "std::string& sfz::trustedFolder()
{
    static thread_local std::string folder;
    return folder;
}

bool sfz::FilePool::checkSample(std::string& filename) const noexcept
{
    if (filename.compare(0, 2, \"//\") == 0
        && (trustedFolder().empty() || filename.compare(0, trustedFolder().size(), trustedFolder()) != 0))
        return false;
")
change(src/sfizz/FilePool.h "class FilePool {" "std::string& trustedFolder();
class FilePool {")
change(src/sfizz/parser/Parser.cpp "    fs::path fullPath =
        (path.empty()" "    if (!_pathsIncluded.empty() && path.generic_u8string().compare(0, 2, \"//\") == 0)
        return;

    fs::path fullPath =
        (path.empty()")
# Names that stand for themselves or for each other would be filled in for ever
change(src/sfizz/parser/Parser.cpp "    bool keepExpanding = true;

    dst.reserve" "    bool keepExpanding = true;
    int passesLeft = 32;

    dst.reserve")
change(src/sfizz/parser/Parser.cpp "                dst.append(def->second);
" "                dst.append(def->second);
                if (dst.size() > 1024 * 1024)
                    return {};
")
change(src/sfizz/parser/Parser.cpp "        keepExpanding = numExpansions > 0;" "        keepExpanding = numExpansions > 0 && --passesLeft > 0;")
# Its assertions stay on in release builds, and each one that fails stops the whole program at once: off, as they are
# meant to be in a release (its own option SFIZZ_RELEASE_ASSERTS changes nothing)
change(cmake/SfizzConfig.cmake "    target_compile_definitions(\"\${NAME}\" PUBLIC \"SFIZZ_ENABLE_RELEASE_ASSERT=1\")
    target_compile_definitions(\"\${NAME}\" PUBLIC \"SFIZZ_ENABLE_RELEASE_DBG=1\")" "    # assertions off")
# An opcode's number too large to read was left out, though the code after it counts on one being there
change(src/sfizz/Opcode.cpp "        if (absl::SimpleAtoi(name.substr(nextNumIndex, numDigits), &returnedValue)) {
            lettersOnlyHash" "        if (!absl::SimpleAtoi(name.substr(nextNumIndex, numDigits), &returnedValue) || returnedValue > 0xffff)
            returnedValue = 0xffff;
        {
            lettersOnlyHash")
# A file that says it holds hours of sound (or none) is damaged: room for all of it would be made at once
change(src/sfizz/FilePool.cpp "    if (channels != 1 && channels != 2)
        return {};
" "    if (channels != 1 && channels != 2)
        return {};
    if (reader->frames() < 1 || reader->frames() > (int64_t { 1 } << 28))
        return {};
")
change(src/sfizz/FilePool.cpp "                    min(returnedValue.end, static_cast<int64_t>(instrumentInfo.loops[0].end - 1));
" "                    min(returnedValue.end, static_cast<int64_t>(instrumentInfo.loops[0].end - 1));
                if (returnedValue.loopStart < 0 || returnedValue.loopEnd <= returnedValue.loopStart) {
                    returnedValue.hasLoop = false;
                    returnedValue.loopStart = sfz::Default::loopStart;
                    returnedValue.loopEnd = sfz::Default::loopEnd;
                }
")
change(src/sfizz/FilePool.cpp "    if (!fs::exists(file))
        return {};
" "    std::error_code existsError;
    if (!fs::exists(file, existsError))
        return {};
")

# On Windows a path made from text is read in the system's own code page, so names outside it (an instrument's, or the
# person's own folder) are not found, and some stop the program. Texts here are UTF-8; an older SFZ may be in that code
# page, so it comes second.
file(WRITE src/sfizz/parser/TextPath.h "#pragma once
#include <ghc/fs_std.hpp>
#include <string>

namespace sfz {
inline fs::path textPath(const std::string& text) noexcept
{
    try { return fs::u8path(text); } catch (...) {}
    try { return fs::path(text); } catch (...) {}
    return \"?\";   // names no file
}
}
")
change(src/sfizz/parser/Parser.h "#include \"../Opcode.h\"" "#include \"../Opcode.h\"
#include \"TextPath.h\"")
change(src/sfizz/FilePool.h "#include \"Config.h\"" "#include \"Config.h\"
#include \"parser/TextPath.h\"")
change(src/sfizz/FilePool.cpp "rootDirectory / filename }" "rootDirectory / textPath(filename) }")
change(src/sfizz/FilePool.cpp "rootDirectory / fileId.filename() }" "rootDirectory / textPath(fileId.filename()) }")
change(src/sfizz/FilePool.cpp "rootDirectory / preloadedFile.first.filename() }" "rootDirectory / textPath(preloadedFile.first.filename()) }")
change(src/sfizz/FilePool.cpp "rootDirectory / id->filename() }" "rootDirectory / textPath(id->filename()) }")
change(src/sfizz/FilePool.cpp "filename = newPath.string();" "filename = newPath.u8string();")
change(src/sfizz/parser/Parser.cpp "includeNewFile(path, nullptr, { start, end });" "includeNewFile(textPath(path), nullptr, { start, end });")
change(src/sfizz/parser/Parser.cpp "fullPath.string()" "fullPath.u8string()")
change(src/sfizz/Synth.cpp "auto newPath_ = path.string();" "auto newPath_ = path.u8string();")
change(src/sfizz/Synth.cpp "->lexically_relative(parser_.originalDirectory());" "->lexically_relative(parser_.originalDirectory()).u8string();")
change(src/sfizz/sfizz.cpp "synth.loadSfzFile(path)" "synth.loadSfzFile(sfz::textPath(path))")
change(src/sfizz/sfizz.cpp "#include \"Synth.h\"" "#include \"Synth.h\"
#include \"parser/TextPath.h\"")
change(src/sfizz/Synth.cpp "fs::last_write_time(file, ec);" "fs::last_write_time(textPath(file), ec);")

# Newer decoders than sfizz's own copies (stb_vorbis 1.22, dr_libs of March 2023), in which damaged files could write
# outside their memory (CVE-2023-45675 to 45682, CVE-2026-29022 and others). Pinned by commit and content.
# GitHub turns build machines away now and then, so this waits and asks again, and then asks a mirror of GitHub.
function(decoder repo commit file sha256 to)
    foreach(wait 0 5 20 60)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep ${wait})
        foreach(url "https://raw.githubusercontent.com/${repo}/${commit}/${file}" "https://cdn.jsdelivr.net/gh/${repo}@${commit}/${file}")
            file(DOWNLOAD "${url}" "${to}" STATUS status TLS_VERIFY ON TIMEOUT 60)
            if(EXISTS "${to}")
                file(SHA256 "${to}" got)
                if(got STREQUAL sha256)
                    return()
                endif()
            endif()
            message(STATUS "${url}: ${status}")
        endforeach()
    endforeach()
    message(FATAL_ERROR "${file} of ${repo} could not be downloaded, or is not the one expected")
endfunction()
set(parts external/st_audiofile/thirdparty)
decoder(nothings/stb 033efa1bcb750136ac98e997d53833b758e0089b stb_vorbis.c
        97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764 ${parts}/stb_vorbis/stb_vorbis.c)
set(dr mackron/dr_libs dfbebc36e7a17a0f9511798c1bd77d96f0e74413)
decoder(${dr} dr_wav.h b5e762adf507b1d7ed02bc479475b5520a80522f32fa8e25701c4279e50f5969 ${parts}/dr_libs/dr_wav.h)
decoder(${dr} dr_flac.h bd569c910a7c465e481fd50af84e2871e81e2154e30ac510d98f953cc0d5a546 ${parts}/dr_libs/dr_flac.h)
decoder(${dr} dr_mp3.h bd539c0cafee96a73b6075607aa3caae375ca1eda7eeb8479b87b33b16212570 ${parts}/dr_libs/dr_mp3.h)
# A recording's comments are not used, and a damaged count of them takes half a minute to get through
change(external/st_audiofile/src/st_audiofile_libs.h "#include \"stb_vorbis.c\"" "#define STB_VORBIS_NO_COMMENTS
#include \"stb_vorbis.c\"")
