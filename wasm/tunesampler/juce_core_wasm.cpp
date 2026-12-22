// JUCE's core module with the file functions it leaves out for WebAssembly. Emscripten's file system answers the
// same calls as Linux, so JUCE's own versions for Linux serve.
#include <dirent.h>
#include <emscripten.h>
#include <fnmatch.h>
#include <juce_core/juce_core.cpp>

namespace juce {
// As in juce_SharedCode_posix.h, for the calls below
static void updateStatInfoForFile(const String& path, bool* isDir, int64* size, Time* modified, Time* created, bool* isReadOnly)
{
    const File f(path);
    if (isDir != nullptr) *isDir = f.isDirectory();
    if (size != nullptr) *size = f.getSize();
    if (modified != nullptr) *modified = f.getLastModificationTime();
    if (created != nullptr) *created = f.getCreationTime();
    if (isReadOnly != nullptr) *isReadOnly = false;
}
File File::getSpecialLocation(SpecialLocationType) { return File("/tmp"); }
} // namespace juce

#include <juce_core/native/juce_CommonFile_linux.cpp>
