# The content system's shared core: the manifest format, the state files, and the
# resolve/fetch/commit pipeline; and the updates that fetch only what differs.
#
# It is deliberately a static library with no xrCore dependency, because the same code has to
# run in three very different places - inside xrCore before the engine exists, inside xrGame,
# and inside the updater, which runs without the game's files and links a second build of it
# (cmake/XRay.Alone.cmake). One implementation, three users.
add_library(xrContentSync STATIC)

target_sources(xrContentSync PRIVATE
    AssetClient.cpp
    AssetClient.h
    ContentChunks.cpp
    ContentChunks.h
    ContentCommit.cpp
    ContentCommit.h
    ContentDownload.cpp
    ContentDownload.h
    ContentManifest.cpp
    ContentManifest.h
    ContentPaths.h
    ContentResolver.cpp
    ContentResolver.h
    ContentState.cpp
    ContentState.h
    EngineUpdate.cpp
    EngineUpdate.h
    ImagePatch.cpp
    ImagePatch.h
    Inflater.h
    LittleEndian.h
    ModuleUpdate.cpp
    ModuleUpdate.h
    RangeStore.cpp
    RangeStore.h
    UpdateApply.cpp
    UpdateApply.h
    UpdateArchive.cpp
    UpdateArchive.h
    UpdateFiles.cpp
    UpdateFiles.h
    UpdateJournal.cpp
    UpdateJournal.h
    UpdatePack.cpp
    UpdatePack.h
    Workers.h
    Platform/Files.h
)
if (WIN32)
    target_sources(xrContentSync PRIVATE Platform/Windows/Files.cpp)
else()
    target_sources(xrContentSync PRIVATE Platform/Linux/Files.cpp)
endif()

target_include_directories(xrContentSync PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")

target_link_libraries(xrContentSync PUBLIC xrNet PRIVATE zstd_decoder ZLIB::ZLIBSTATIC)

set_target_properties(xrContentSync PROPERTIES
    FOLDER "xrContentSync"
)
