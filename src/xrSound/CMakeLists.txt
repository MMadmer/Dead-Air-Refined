add_library(xrSound OBJECT)

target_sources_grouped(
    TARGET xrSound
    NAME "Kernel"
    FILES
    Sound.cpp
    Sound.h
    SoundRender.h
    stdafx.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Core"
    FILES
    MaterialSounds.cpp
    MaterialSounds.h
    SoundEvent.cpp
    SoundEvent.h
    SoundMixTable.cpp
    SoundMixTable.h
    SoundNames.cpp
    SoundNames.h
    SoundRender_Core.cpp
    SoundRender_Core.h
    SoundRender_Rights.cpp
    SoundRules.cpp
    SoundRules.h
    SoundSelection.cpp
    SoundSelection.h
    SoundTable.h
    SoundTypes.h
    VolumeHold.h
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
    SoundAcoustics.h
    SoundGeometry.cpp
    SoundGeometry.h
    SoundMesh.h
    SoundPace.h
    SoundPath.cpp
    SoundPath.h
    SoundRender_Environment.cpp
    SoundRender_Environment.h
    SoundRoutes.cpp
    SoundRoutes.h
    SoundSky.cpp
    SoundSky.h
    SoundRoom.cpp
    SoundRoom.h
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
    SoundFindings.cpp
    SoundFindings.h
    SoundJob.h
    SoundLevels.cpp
    SoundLevels.h
    SoundRender_Source.cpp
    SoundRender_Source.h
)

target_sources_grouped(
    TARGET xrSound
    NAME "Output"
    FILES
    SoundDevice.cpp
    SoundDevice.h
    SoundFeed.cpp
    SoundFeed.h
    SoundFilms.cpp
    SoundFilms.h
    SoundFrame.h
    SoundMix.cpp
    SoundMix.h
    SoundMixer.cpp
    SoundMixer.h
    SoundMusic.cpp
    SoundMusic.h
    SoundRender_Effects.cpp
    SoundRender_Effects.h
    SoundStream.cpp
    SoundStream.h
    SoundVoice.cpp
    SoundVoice.h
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
    xrDevices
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
