# A developer's tool, never shipped to a player: the engine's own sound modules without a device
# (docs/dead-air/SOUND.md, "The check without a device").
add_executable(GrizzlySound EXCLUDE_FROM_ALL)

set(_cdb "${CMAKE_SOURCE_DIR}/src/xrCDB")
set(_tests "${CMAKE_SOURCE_DIR}/src/tests")
set(_checks "${_tests}/sound")
target_sources(GrizzlySound PRIVATE
    Audit.cpp
    Audit.h
    GrizzlySound.cpp
    "${_tests}/engine_data.cpp"
    "${_tests}/engine_data.h"
    "${_checks}/SoundMeter.cpp"
    "${_checks}/SoundMeter.h"
    "${_checks}/SoundScene.cpp"
    "${_checks}/SoundScene.h"
    # Of the collision only what a ray needs: the rest of the module knows the game.
    "${_cdb}/SoundMesh.cpp"
    "${_cdb}/xrCDB.cpp"
    "${_cdb}/xrCDB_Collector.cpp"
    "${_cdb}/xrCDB_ray.cpp"
    "${_cdb}/xrCDB_tree.cpp"
)
set_source_files_properties(
    "${_cdb}/SoundMesh.cpp" "${_cdb}/xrCDB.cpp" "${_cdb}/xrCDB_Collector.cpp" "${_cdb}/xrCDB_ray.cpp" "${_cdb}/xrCDB_tree.cpp"
    PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(GrizzlySound PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals"
)

target_compile_definitions(GrizzlySound PRIVATE GRIZZLY_TESTS_FOLDER="${_tests}")

target_link_libraries(GrizzlySound PRIVATE
    xrCore
    xrDevices
    xrMaterialSystem
    xrSound
    xrVoxel
    xrXms
    OpenAL::OpenAL
    Ogg::Ogg
    Vorbis::Vorbis
    Vorbis::VorbisFile
)

set_target_properties(GrizzlySound PROPERTIES
    FOLDER "Utilities"
)

add_custom_command(TARGET GrizzlySound POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:OpenAL::OpenAL>" "$<TARGET_FILE_DIR:GrizzlySound>"
    VERBATIM
)
