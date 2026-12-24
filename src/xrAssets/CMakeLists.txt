# What the game's data comes over: the lane of loads, the stores of what they bring and the store of what is
# derived from it (docs/dead-air/ASSETS.md).
add_library(xrAssets OBJECT)

target_sources_grouped(
    TARGET xrAssets
    NAME "Kernel"
    FILES
    Cooked.cpp
    Cooked.h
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
    zstd_decoder
)

target_precompile_headers(xrAssets
    PRIVATE
    stdafx.h
)
