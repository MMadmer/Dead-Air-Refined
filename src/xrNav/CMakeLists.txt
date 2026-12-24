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
    "Mover.h"
    "Path.cpp"
    "Path.h"
    "Service.cpp"
    "Service.h"
    "Space.h"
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
