add_library(xrCrowd OBJECT)

target_sources_grouped(
    TARGET xrCrowd
    NAME "Kernel"
    FILES
    "stdafx.h"
)

target_sources_grouped(
    TARGET xrCrowd
    NAME "Crowds"
    FILES
    "Ground.cpp"
    "Ground.h"
    "Lanes.cpp"
    "Lanes.h"
    "Places.cpp"
    "Places.h"
    "Service.cpp"
    "Service.h"
    "Ways.cpp"
    "Ways.h"
)

target_include_directories(xrCrowd
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrCrowd
    PRIVATE
    xrCore
)

target_precompile_headers(xrCrowd
    PRIVATE
    stdafx.h
)
