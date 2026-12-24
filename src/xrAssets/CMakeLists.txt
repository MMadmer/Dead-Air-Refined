# What the game's data comes over: the lane of loads and the stores of what they bring (docs/dead-air/ASSETS.md).
add_library(xrAssets OBJECT)

target_sources_grouped(
    TARGET xrAssets
    NAME "Kernel"
    FILES
    Lane.cpp
    Lane.h
    Store.h
)

target_include_directories(xrAssets
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrAssets
    PRIVATE
    xrCore
)

target_precompile_headers(xrAssets
    PRIVATE
    stdafx.h
)
