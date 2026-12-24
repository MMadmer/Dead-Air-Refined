# The content system's shared core: the manifest format, hashing, the state files, and the
# resolve/fetch/commit pipeline.
#
# It is deliberately a static library with no xrCore dependency, because the same code has to
# run in three very different places - inside xrCore before the engine exists, inside xrGame,
# and inside the standalone updater executable, which the packaging script compiles straight
# from these sources rather than linking a CMake artefact. One implementation, three linkers.
add_library(xrContentSync STATIC)

target_sources(xrContentSync PRIVATE
    ContentHash.cpp
    ContentHash.h
    ContentManifest.cpp
    ContentManifest.h
)
# What fetches and changes an installation is of Windows, as the installation is.
if (WIN32)
    target_sources(xrContentSync PRIVATE
        ContentChunks.cpp
        ContentChunks.h
        ContentCommit.cpp
        ContentCommit.h
        ContentDownload.cpp
        ContentDownload.h
        ContentPaths.h
        ContentResolver.cpp
        ContentResolver.h
        ContentState.cpp
        ContentState.h
        EngineUpdate.cpp
        EngineUpdate.h
        HttpClient.cpp
        HttpClient.h
        ImagePatch.cpp
        ImagePatch.h
        Inflater.h
        ModuleUpdate.cpp
        ModuleUpdate.h
        RangeStore.cpp
        RangeStore.h
        UpdateFiles.cpp
        UpdateFiles.h
        UpdateJournal.cpp
        UpdateJournal.h
        UpdatePack.cpp
        UpdatePack.h
    )
endif()

target_include_directories(xrContentSync PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

target_link_libraries(xrContentSync PRIVATE zstd_decoder ZLIB::ZLIBSTATIC $<$<PLATFORM_ID:Linux>:OpenSSL::Crypto>)

set_target_properties(xrContentSync PROPERTIES
    FOLDER "xrContentSync"
)
