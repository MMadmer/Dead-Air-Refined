add_library(xrLocalization OBJECT)

target_sources_grouped(
    TARGET xrLocalization
    NAME "Languages"
    FILES
    Languages.cpp
    Languages.h
)

target_sources_grouped(
    TARGET xrLocalization
    NAME "Texts"
    FILES
    StringTable.cpp
    StringTable.h
    TableCache.cpp
    TableCache.h
    TextFiles.cpp
    TextFiles.h
    TextMarks.cpp
    TextMarks.h
    TextSigns.h
)

target_include_directories(xrLocalization
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrLocalization
    PUBLIC

    PRIVATE
    xrCore
)

target_precompile_headers(xrLocalization
    PRIVATE
    stdafx.h
)
