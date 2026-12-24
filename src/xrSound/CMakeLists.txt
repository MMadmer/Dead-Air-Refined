add_library(xrSound OBJECT)

target_sources_grouped(
    TARGET xrSound
    NAME "Kernel"
    FILES
    Sound.cpp
    Sound.h
    SoundRender.h
    stdafx.cpp
    stdafx.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Core"
    FILES
    SoundRender_Core.cpp
    SoundRender_Core.h
    SoundRender_Rights.cpp
)

target_sources_grouped(
    TARGET xrSound
    NAME "Emitter"
    FILES
    SoundRender_Emitter.cpp
    SoundRender_Emitter.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Environment"
    FILES
    SoundRender_Environment.cpp
    SoundRender_Environment.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Scene"
    FILES
    SoundRender_Scene.cpp
    SoundRender_Scene.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Source"
    FILES
    SoundCache.cpp
    SoundCache.h
    SoundCatalog.cpp
    SoundCatalog.h
    SoundFile.cpp
    SoundFile.h
    SoundJob.h
    SoundRender_Source.cpp
    SoundRender_Source.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Output"
    FILES
    da_thread_music.cpp
    SoundDevice.cpp
    SoundDevice.h
    SoundRender_Effects.cpp
    SoundRender_Effects.h
    SoundRender_Target.cpp
    SoundRender_Target.h
    SoundStream.cpp
    SoundStream.h
)

target_include_directories(xrSound
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/src/xrEngine"
)

target_link_libraries(xrSound
    PRIVATE
    xrCore
    xrCDB
    xrMaterialSystem
    OpenAL::OpenAL
    Ogg::Ogg
    Vorbis::Vorbis
    Vorbis::VorbisFile
)

target_precompile_headers(xrSound
    PRIVATE
    stdafx.h
)
