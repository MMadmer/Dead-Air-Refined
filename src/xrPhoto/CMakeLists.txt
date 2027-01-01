add_library(xrPhoto OBJECT)

target_sources(xrPhoto
    PRIVATE
    "Eye.cpp"
    "Eye.h"
    "Look.cpp"
    "Look.h"
    "Rows.cpp"
    "Rows.h"
    "Session.cpp"
    "Session.h"
    "stdafx.h"
    "World.h"
)

target_include_directories(xrPhoto
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrPhoto
    PRIVATE
    xrCore
)

target_precompile_headers(xrPhoto
    PRIVATE
    stdafx.h
)
