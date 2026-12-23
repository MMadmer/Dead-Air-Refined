add_library(xrMaterialSystem OBJECT)

target_sources_grouped(
    TARGET xrMaterialSystem
    NAME "Kernel"
    FILES
    GameMtlLib.cpp
    GameMtlLib.h
    GameMtlLib_Engine.cpp
)

target_include_directories(xrMaterialSystem
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrMaterialSystem
    PUBLIC

    PRIVATE
    xrCore
)

target_precompile_headers(xrMaterialSystem
    PRIVATE
    stdafx.h
)
