# The windows of the game: view models, the stage they stand on and the views. The game itself is not included here
# (tools/check/layers.py); it fills the models from src/xrGame/interface.
add_library(xrInterface OBJECT)

target_sources(xrInterface PRIVATE
    pch.hpp
    Platform/HtmlPainter.h
)

target_include_directories(xrInterface
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/sdk/include"
)

target_link_libraries(xrInterface
    PRIVATE
    xrContentSync
    xrCore
    xrEngine
    xrImGui
    xrLocalization
    xrNet
    xrScriptEngine
    xrServices
    xrSound
    xrUICore
    litehtml
)

if (WIN32)
    set(_painter Platform/Windows/HtmlPainter.cpp)
    target_link_libraries(xrInterface PRIVATE d2d1 dwrite windowscodecs)
else()
    set(_painter Platform/Linux/HtmlPainter.cpp)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(PangoCairo REQUIRED IMPORTED_TARGET pangocairo)
    target_link_libraries(xrInterface PRIVATE PkgConfig::PangoCairo)
endif()
target_sources(xrInterface PRIVATE ${_painter})
# The words of the systems' headers stay in the file that takes them.
set_source_files_properties(${_painter} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

target_precompile_headers(xrInterface PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/pch.hpp>")

foreach (_folder IN ITEMS Model Stage Views/Hud Views/Items Views/Inventory Views/Pda Views/Talk Views/Menu Views/Services Views/Lessons Views/Debug Views/Photo Views/Kit)
    add_subdirectory(${_folder})
endforeach()
