# Small changes that let sfizz and JUCE run in a browser's audio thread, made in the build's own checkout.
#   cmake -DWHAT=sfizz|juce -P patch.cmake      (run in the checkout's folder)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ChangeText.cmake")

if(WHAT STREQUAL "sfizz")
    include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/PatchSfizz.cmake")   # what the plugin has too
    # Whole samples in memory, and no threads: the audio thread of a page has neither a disk nor threads
    change(src/Config.h.in "loadInRam { false }" "loadInRam { true }")
    change(src/sfizz/FilePool.h "loadInRam { config::loadInRam }" "loadInRam { true }")
    change(src/sfizz/FilePool.h "dispatchThread { &FilePool::dispatchingJob, this }" "dispatchThread {}")
    change(src/sfizz/FilePool.h "garbageThread { &FilePool::garbageJob, this }" "garbageThread {}")
    change(src/sfizz/FilePool.cpp "threadPool(globalThreadPool())" "threadPool()")
    change(src/sfizz/FilePool.cpp "    garbageThread.join()" "    if (garbageThread.joinable()) garbageThread.join()")
    change(src/sfizz/FilePool.cpp "    dispatchThread.join()" "    if (dispatchThread.joinable()) dispatchThread.join()")
    change(external/atomic_queue/include/atomic_queue/defs.h "#error \"Unknown CPU architecture.\""
           "namespace atomic_queue { constexpr int CACHE_LINE_SIZE = 64; static inline void spin_loop_pause() noexcept {} }")
elseif(WHAT STREQUAL "juce")
    change(modules/juce_core/native/juce_ThreadPriorities_native.h "#if JUCE_LINUX || JUCE_BSD" "#if JUCE_WASM || JUCE_LINUX || JUCE_BSD")
    change(modules/juce_data_structures/app_properties/juce_PropertiesFile.cpp "#elif JUCE_LINUX || JUCE_BSD || JUCE_ANDROID"
           "#elif JUCE_WASM || JUCE_LINUX || JUCE_BSD || JUCE_ANDROID")
else()
    message(FATAL_ERROR "WHAT is '${WHAT}'")
endif()
