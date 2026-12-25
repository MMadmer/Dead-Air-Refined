add_library(xrNav OBJECT)

target_sources_grouped(
    TARGET xrNav
    NAME "Kernel"
    FILES
    "stdafx.h"
)

target_sources_grouped(
    TARGET xrNav
    NAME "Navigation"
    FILES
    "AirCast.h"
    "AirColumn.cpp"
    "AirColumn.h"
    "AirPilot.cpp"
    "AirPilot.h"
    "AirSearch.cpp"
    "AirSearch.h"
    "AirSpace.cpp"
    "AirSpace.h"
    "Avoidance.cpp"
    "Avoidance.h"
    "ClimbBody.cpp"
    "ClimbBody.h"
    "Crossing.cpp"
    "Crossing.h"
    "DriveGoals.h"
    "FlightBody.cpp"
    "FlightBody.h"
    "FlightFigures.cpp"
    "FlightFigures.h"
    "Floor.h"
    "Foothold.cpp"
    "Foothold.h"
    "Leap.cpp"
    "Leap.h"
    "Mover.h"
    "Path.cpp"
    "Path.h"
    "Profile.h"
    "Pursuit.h"
    "RoadPilot.cpp"
    "RoadPilot.h"
    "RoadSearch.cpp"
    "RoadSearch.h"
    "RoadSpace.cpp"
    "RoadSpace.h"
    "Service.cpp"
    "Service.h"
    "Space.h"
    "SurfaceFloor.h"
    "SurfaceSearch.cpp"
    "SurfaceSearch.h"
    "SurfaceSpace.cpp"
    "SurfaceSpace.h"
    "SurfaceTile.cpp"
    "SurfaceTile.h"
    "TileStore.h"
    "Turns.cpp"
    "Turns.h"
    "Vehicle.h"
)

xray_kernels(xrNav TO_AVX2 AirCast.kernels.cpp)

target_include_directories(xrNav
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrNav
    PRIVATE
    xrCore
)

target_precompile_headers(xrNav
    PRIVATE
    stdafx.h
)
