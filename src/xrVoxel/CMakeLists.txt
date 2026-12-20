# The voxel terrain core (docs/dead-air/VOXEL_TERRAIN.md): a library of its own behind a C interface, shared by the
# engine and by tools. It depends on nothing of the engine, so that a tool can load it from an installed game.
add_library(xrVoxel SHARED)

target_sources(xrVoxel PRIVATE
    version.rc
    vox_collider.cpp
    vox_core.h
    vox_edit.cpp
    vox_field.cpp
    vox_file.cpp
    vox_mesh.cpp
    vox_stream.cpp
    xrVoxel.h
)
set_property(SOURCE version.rc APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/xrCore/ProductVersion.h"
    "${CMAKE_SOURCE_DIR}/src/xrCore/ModuleVersion.rc2"
)

target_include_directories(xrVoxel PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_compile_definitions(xrVoxel PRIVATE XRVOXEL_EXPORTS)
# One field gives the same mesh on every machine.
target_compile_options(xrVoxel PRIVATE /fp:precise)

set_target_properties(xrVoxel PROPERTIES
    PREFIX ""
)

# The core's proof and its measurements: xrVoxelTest [bench].
add_executable(xrVoxelTest EXCLUDE_FROM_ALL tests/voxel_test.cpp)
target_link_libraries(xrVoxelTest PRIVATE xrVoxel)
