# The game in its modules, from the one the others stand on to the one nothing stands on (docs/dead-air/ENGINE_ARCHITECTURE.md,
# section 2). A module is a folder and a target of its own; the common header brings the engine and nothing of the game, so
# a file names what it uses, and tools/check/layers.py holds which modules it may ask.
function(xray_game_module target)
    add_library(${target} OBJECT)
    target_sources(${target} PRIVATE ${ARGN})
    target_include_directories(${target}
        PRIVATE
        "${CMAKE_SOURCE_DIR}/src/xrGame"
        "${CMAKE_SOURCE_DIR}/src"
        "${CMAKE_SOURCE_DIR}/sdk/include"
    )
    target_link_libraries(${target}
        PRIVATE
        xrContentSync
        xrCore
        xrEngine
        xrLocalization
        xrMaterialSystem
        xrNet
        xrServices
        xrImGui
        xrInterface
        xrAICore
        xrNav
        xrUICore
        xrSound
        xrScriptEngine
        xrCDB
        xrPhysics
    )
    target_precompile_headers(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_SOURCE_DIR}/src/xrGame/StdAfx.h>")
endfunction()

foreach (_folder IN ITEMS base alife object level item player creature place interface script run)
    add_subdirectory(${_folder})
endforeach()
