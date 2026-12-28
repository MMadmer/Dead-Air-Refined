add_library(xrCore OBJECT)

target_sources_grouped(
    TARGET xrCore
    NAME "Animation"
    FILES
    Animation/Blends.cpp
    Animation/Blends.h
    Animation/Bone.cpp
    Animation/Bone.hpp
    Animation/BoneTree.cpp
    Animation/BoneTree.h
    Animation/ClipSet.cpp
    Animation/ClipSet.h
    Animation/Envelope.cpp
    Animation/Envelope.hpp
    Animation/interp.cpp
    Animation/CarriedPose.cpp
    Animation/CarriedPose.h
    Animation/Dangling.cpp
    Animation/Dangling.h
    Animation/Gait.cpp
    Animation/Gait.h
    Animation/KeyLanes.h
    Animation/Motion.cpp
    Animation/Motion.hpp
    Animation/AnimationBlendSettings.hpp
    Animation/SkeletonMotionDefs.hpp
    Animation/Limbs.cpp
    Animation/Limbs.h
    Animation/LoopSeam.cpp
    Animation/LoopSeam.h
    Animation/MotionMix.cpp
    Animation/MotionMix.h
    Animation/PoseLayers.cpp
    Animation/PoseLayers.h
    Animation/PoseSearch.cpp
    Animation/PoseSearch.h
    Animation/PosePhase.cpp
    Animation/PosePhase.h
    Animation/PoseStamp.h
    Animation/PostProcess.cpp
    Animation/PostProcess.hpp
    Animation/SkeletonMotions.cpp
    Animation/SkeletonMotions.hpp
    Animation/Springs.h
    Animation/WayBend.cpp
    Animation/WayBend.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Common"
    FILES
    ../Common/Common.hpp
    ../Common/Config.hpp
    ../Common/FSMacros.hpp
    ../Common/LevelGameDef.h
    ../Common/Noncopyable.hpp
)

target_sources_grouped(
    TARGET xrCore
    NAME "Common\\Object"
    FILES
    ../Common/object_broker.h
    ../Common/object_cloner.h
    ../Common/object_comparer.h
    ../Common/object_destroyer.h
    ../Common/object_interfaces.h
    ../Common/object_loader.h
    ../Common/object_saver.h
    ../Common/object_type_traits.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Compression\\lz"
    FILES
    LzHuf.cpp
    lzhuf.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Compression\\lzo"
    FILES
    Compression/rt_compressor.cpp
    Compression/rt_compressor.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Containers"
    FILES
    Containers/FixedMap.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Content"
    FILES
    Content/ContentPin.cpp
    Content/ContentPin.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Crypto"
    FILES
    Crypto/trivial_encryptor.cpp
    Crypto/trivial_encryptor.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Debug core"
    FILES
    Debug/CrashReport.cpp
    Debug/CrashReport.h
    Debug/Report/Block.h
    Debug/Report/Link.h
    Debug/Report/Manifest.cpp
    Debug/Report/Report.h
    Debug/Report/Reporter.cpp
    Debug/Report/Stacks.cpp
    Debug/Report/Text.cpp
    Hitches.cpp
    Hitches.h
    Prof.cpp
    Prof.h
    xrDebug.cpp
    xrDebug.h
    xrDebug_macros.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Debug core\\StackTrace"
    FILES
    Debug/StackTrace.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Events"
    FILES
    Events/Notifier.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "FMesh"
    FILES
    BoneSet.h
    FMesh.hpp
    MotionFlags.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "FS"
    FILES
    FileSystem.h
    FS.cpp
    FS.h
    FS_internal.h
    DiskFiles.cpp
    DiskFiles.h
    FileIndex.cpp
    FileIndex.h
    LocatorAPI.cpp
    LocatorAPI.h
    LocatorAPI_defs.cpp
    LocatorAPI_defs.h
    log.cpp
    log.h
    NET_utils.cpp
    net_utils.h
    ReadAhead.cpp
    ReadAhead.h
    SettingsFile.cpp
    SettingsFile.h
    xr_ini.cpp
    xr_ini.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "XMS"
    FILES
    XMS/xms_assets.cpp
    XMS/xms_assets.h
    XMS/xms_catalog.cpp
    XMS/xms_catalog.h
    XMS/xms_characters.cpp
    XMS/xms_characters.h
    XMS/xms_core.cpp
    XMS/xms_core.h
    XMS/xms_cut_clip.cpp
    XMS/xms_cut_clip.h
    XMS/xms_inherit.h
    XMS/xms_items.cpp
    XMS/xms_items.h
    XMS/xms_level_edits.cpp
    XMS/xms_level_edits.h
    XMS/xms_level_things.cpp
    XMS/xms_level_things.h
    XMS/xms_ltx.cpp
    XMS/xms_ltx.h
    XMS/xms_netmark.cpp
    XMS/xms_netmark.h
    XMS/xms_netrule.h
    XMS/xms_play_order.cpp
    XMS/xms_play_order.h
    XMS/xms_tables.cpp
    XMS/xms_tables.h
    XMS/xms_ltxp.cpp
    XMS/xms_ltxp.h
    XMS/xms_luadata.cpp
    XMS/xms_luadata.h
    XMS/xms_xml.cpp
    XMS/xms_xml.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Platform"
    FILES
    Platform/Fault.h
    Platform/File.cpp
    Platform/File.h
    Platform/FileDetails.h
    Platform/Library.h
    Platform/LocalPipe.h
    Platform/Memory.h
    Platform/Program.h
    Platform/Sampler.cpp
    Platform/Sampler.h
    Platform/Shortcuts.h
    Platform/Speech.h
    Platform/System.h
    Platform/Thread.h
    Platform/VideoFile.h
    Platform/WatchedThread.h
    Platform/WideText.h
)

# The system's side of it. A file of its own each: the system's headers and macros stay in it.
if (WIN32)
    set(XRAY_PLATFORM_SOURCES
        Platform/Windows/Fault.cpp
        Platform/Windows/File.cpp
        Platform/Windows/FileDetails.cpp
        Platform/Windows/Headers.h
        Platform/Windows/Library.cpp
        Platform/Windows/LocalPipe.cpp
        Platform/Windows/Memory.cpp
        Platform/Windows/ProcessMemory.h
        Platform/Windows/Program.cpp
        Platform/Windows/Report/Dump.cpp
        Platform/Windows/Report/Game.h
        Platform/Windows/Report/Link.cpp
        Platform/Windows/Report/Process.cpp
        Platform/Windows/Report/Threads.cpp
        Platform/Windows/Sampler.cpp
        Platform/Windows/Shortcuts.cpp
        Platform/Windows/Speech.cpp
        Platform/Windows/StackTrace.cpp
        Platform/Windows/Symbols.h
        Platform/Windows/System.cpp
        Platform/Windows/Thread.cpp
        Platform/Windows/ThreadState.h
        Platform/Windows/VideoFile.cpp
        Platform/Windows/WideText.cpp
    )
else()
    set(XRAY_PLATFORM_SOURCES
        Platform/Linux/Fault.cpp
        Platform/Linux/File.cpp
        Platform/Linux/FileDetails.cpp
        Platform/Linux/Library.cpp
        Platform/Linux/LocalPipe.cpp
        Platform/Linux/Memory.cpp
        Platform/Linux/Names.cpp
        Platform/Linux/Names.h
        Platform/Linux/ProcessMemory.h
        Platform/Linux/Program.cpp
        Platform/Linux/Report/Dump.cpp
        Platform/Linux/Report/ElfFile.cpp
        Platform/Linux/Report/ElfFile.h
        Platform/Linux/Report/Game.h
        Platform/Linux/Report/Link.cpp
        Platform/Linux/Report/Process.cpp
        Platform/Linux/Report/Threads.cpp
        Platform/Linux/Sampler.cpp
        Platform/Linux/ScriptFiles.cpp
        Platform/Linux/Shortcuts.cpp
        Platform/Linux/Speech.cpp
        Platform/Linux/StackTrace.cpp
        Platform/Linux/System.cpp
        Platform/Linux/Thread.cpp
        Platform/Linux/ThreadState.h
        Platform/Linux/VideoFile.cpp
        Platform/Linux/WideText.cpp
    )
endif()
target_sources_grouped(TARGET xrCore NAME "Platform\\System" FILES ${XRAY_PLATFORM_SOURCES})
set_source_files_properties(${XRAY_PLATFORM_SOURCES} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

target_sources_grouped(
    TARGET xrCore
    NAME "smart_cast"
    FILES
    smart_cast.cpp
    smart_cast.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "intrusive_ptr"
    FILES
    intrusive_ptr.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Kernel"
    FILES
    FTimer.cpp
    FrameClock.h
    FTimer.h
    xrCore.cpp
    xrCore.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Kernel\\Common"
    FILES
    ../Common/light_material.h
    ../Common/GUID.hpp
    ../Common/LevelStructure.hpp
    ../Common/Util.hpp
)

target_sources_grouped(
    TARGET xrCore
    NAME "Math"
    FILES
    _bitwise.h
    _color.h
    _compressed_normal.cpp
    _compressed_normal.h
    _cylinder.cpp
    _cylinder.h
    _fbox.h
    _fbox2.h
    _flags.h
    Cpu.cpp
    Cpu.h
    _matrix.h
    _matrix33.h
    _obb.h
    _plane.h
    _plane2.h
    _quaternion.h
    _random.h
    AnyButLast.h
    _rect.h
    _sphere.h
    _vector2.h
    _vector3d.h
    _vector3d_ext.h
    _vector4.h
    math_constants.h
    vector.h
    xr_types.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Math\\Extensions"
    FILES
    _std_extensions.cpp
    _std_extensions.h
    clsid.cpp
    clsid.h
    Delegate.h
    xr_token.cpp
    xr_token.h
    xr_trims.cpp
    xr_trims.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Math\\RNG"
    FILES
    Math/matrix.cpp
    Math/normalize.cpp
    Math/quaternion.cpp
    Math/Random.cpp
    Math/vector.cpp
    Math/vector3d_ext.cpp
    Math/Random32.hpp
    Math/SurfaceSampler.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Math\\STLext"
    FILES
    FixedVector.cpp
    FixedVector.h
    xrPool.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Memory"
    FILES
    Memory/Scratch.cpp
    Memory/Scratch.h
    Memory/xalloc.h
    xrMemory.cpp
    xrMemory.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "OS"
    FILES
    os_clipboard.cpp
    os_clipboard.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "PCH"
    FILES
    stdafx.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "PostProcess"
    FILES
    PostProcess/PPInfo.cpp
    PostProcess/PPInfo.hpp
)

target_sources_grouped(
    TARGET xrCore
    NAME "shared memory/string library"
    FILES
    crc32.cpp
    string_concatenations.h
    xr_resource.h
    InternPool.h
    xrsharedmem.cpp
    xrsharedmem.h
    xrstring.cpp
    xrstring.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Text"
    FILES
    Text/CodePage.cpp
    Text/CodePage.h
    Text/PathParts.h
    Text/Scan.cpp
    Text/Scan.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Threading"
    FILES
    Threading/ContentWorkers.cpp
    Threading/Lock.cpp
    Threading/Lock.hpp
    Threading/OwnThread.h
    Threading/ParallelFor.hpp
    Threading/ScopeLock.hpp
    Threading/SharedLock.hpp
    Threading/Task.hpp
    Threading/TaskManager.cpp
    Threading/TaskManager.hpp
)

target_sources_grouped(
    TARGET xrCore
    NAME "Threading\\Util"
    FILES
    Threading/ThreadUtil.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "Simd"
    FILES
    Simd/Kernels.cpp
    Simd/Kernels.h
    Simd/Lanes.h
)

target_sources_grouped(
    TARGET xrCore
    NAME "XML"
    FILES
    XML/XMLDocument.cpp
    XML/XMLDocument.hpp
    XML/ModScript.cpp
    XML/ModScript.h
    XML/XmlLayers.cpp
    XML/XmlLayers.h
    XML/XmlTree.cpp
    XML/XmlTree.h
)

target_include_directories(xrCore
    PUBLIC
    "${CMAKE_SOURCE_DIR}/Externals"

    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)

target_include_directories(xrCore SYSTEM PUBLIC
    "${XRAY_SDK_INCLUDE_DIR}"
)

target_link_libraries(xrCore
    PUBLIC
    SDL3::SDL3

    PRIVATE
    xrContentSync
    xrNet
    ZLIB::ZLIBSTATIC
    MINIZIP::minizipstatic
    $<$<STREQUAL:${MEMORY_ALLOCATOR},mimalloc>:mimalloc>
    LZO::LZO
)

# On the one file that says them: a commit compiles nothing else again.
set_property(SOURCE xrCore.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    "GIT_INFO_CURRENT_COMMIT=\"${XRAY_GIT_SHA}\""
    "GIT_INFO_CURRENT_BRANCH=\"${XRAY_GIT_BRANCH}\""
    "GIT_INFO_CURRENT_DATE=\"${XRAY_GIT_DATE}\""
)

if (MEMORY_ALLOCATOR STREQUAL "mimalloc")
    target_compile_definitions(xrCore PRIVATE USE_MIMALLOC)
else()
    target_compile_definitions(xrCore PRIVATE USE_PURE_ALLOC)
endif()

target_precompile_headers(xrCore
    PRIVATE
    stdafx.h
)
