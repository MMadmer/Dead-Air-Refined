add_library(xrCDB OBJECT)

target_sources_grouped(
    TARGET xrCDB
    NAME "engine"
    FILES
    ISpatial.cpp
    ICollisionForm.h
    ISpatial.h
    SoundMesh.cpp
    SpatialIndex.cpp
    SpatialIndex.h
    xr_area.cpp
    xr_area.h
    xr_area_query.cpp
    xr_area_raypick.cpp
    xr_collide_defs.h
    xrXRC.cpp
    xrXRC.h
)

target_sources_grouped(
    TARGET xrCDB
    NAME "Kernel"
    FILES
    Cull.h
    Frustum.cpp
    Frustum.h
    Intersect.hpp
    stdafx.h
    TreeWalk.h
    xrCDB.cpp
    xrCDB.h
    xrCDB_box.cpp
    xrCDB_Collector.cpp
    xrCDB_frustum.cpp
    xrCDB_ray.cpp
    xrCDB_tree.cpp
    xrCDB_tree.h
)

xray_kernels(xrCDB Cull.kernels.cpp TO_AVX2 TreeWalk.kernels.cpp)

target_include_directories(xrCDB
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals"
    "${CMAKE_SOURCE_DIR}/Externals/imgui"
)

target_link_libraries(xrCDB
    PRIVATE
    xrCore
    xrVoxel
)

target_precompile_headers(xrCDB
    PRIVATE
    stdafx.h
)
