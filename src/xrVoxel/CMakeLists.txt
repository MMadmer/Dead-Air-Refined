# The voxel terrain core (docs/dead-air/VOXEL_TERRAIN.md): a library of its own behind a C interface, shared by the
# engine and by tools. It depends on nothing of the engine, so that a tool can load it from an installed game: of the
# platform layer it has its own copy.
add_library(xrVoxel SHARED)

target_sources(xrVoxel PRIVATE
    ../xrCore/Platform/${CMAKE_SYSTEM_NAME}/Memory.cpp
    ../xrCore/Platform/${CMAKE_SYSTEM_NAME}/Thread.cpp
    vox_collider.cpp
    vox_core.h
    vox_edit.cpp
    vox_field.cpp
    vox_file.cpp
    vox_mesh.cpp
    vox_stream.cpp
    xrVoxel.h
)
if (WIN32)
    target_sources(xrVoxel PRIVATE version.rc ../xrCore/Platform/Windows/WideText.cpp)
    set_property(SOURCE version.rc APPEND PROPERTY OBJECT_DEPENDS
        "${CMAKE_SOURCE_DIR}/src/xrCore/ProductVersion.h"
    )
else()
    target_link_options(xrVoxel PRIVATE "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exports.map")
    set_property(TARGET xrVoxel APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/exports.map")
    xray_split_symbols(xrVoxel)
endif()

target_include_directories(xrVoxel PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_compile_definitions(xrVoxel PRIVATE XRVOXEL_EXPORTS)
# One field gives the same mesh on every machine.
target_compile_options(xrVoxel PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise,-ffp-model=precise>)

# The core's proof and its measurements: xrVoxelTest [bench].
add_executable(xrVoxelTest EXCLUDE_FROM_ALL ../tests/voxel/voxel_test.cpp)
target_link_libraries(xrVoxelTest PRIVATE xrVoxel)
