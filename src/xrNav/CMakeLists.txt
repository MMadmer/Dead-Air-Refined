add_library(xrNav OBJECT)

target_sources_grouped(
    TARGET xrNav
    NAME "Kernel"
    FILES
    "stdafx.h"
    "stdafx.cpp"
)

target_sources_grouped(
    TARGET xrNav
    NAME "Navigation"
    FILES
    "AirColumn.cpp"
    "AirColumn.h"
    "AirPilot.cpp"
    "AirPilot.h"
    "AirSearch.cpp"
    "AirSearch.h"
    "AirSpace.cpp"
    "AirSpace.h"
    "Crossing.cpp"
    "Crossing.h"
    "FlightBody.cpp"
    "FlightBody.h"
    "FlightFigures.cpp"
    "FlightFigures.h"
    "Leap.cpp"
    "Leap.h"
    "Mover.h"
    "Path.cpp"
    "Path.h"
    "Profile.h"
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
)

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
