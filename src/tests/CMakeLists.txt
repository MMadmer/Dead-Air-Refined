# GrizzlyTests: the engine's own objects under test, without a window, a renderer or a game. A suite is a file
# <area>_tests.cpp of this folder. Not a part of the build of the game: cmake/XRay.Tests.cmake says how they are run.
include("${CMAKE_SOURCE_DIR}/cmake/XRay.Program.cmake")

file(GLOB _tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*_tests.cpp")
file(GLOB _fuzz_base CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/base/*.cpp")
file(GLOB _fuzz_game CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/game/*.cpp")
add_executable(GrizzlyTests EXCLUDE_FROM_ALL check.h main.cpp ${_tests}
    fuzz/fuzz.cpp fuzz/fuzz.h ${_fuzz_base} ${_fuzz_game}
    sound/SoundMeter.cpp sound/SoundMeter.h sound/SoundScene.cpp sound/SoundScene.h)
target_include_directories(GrizzlyTests PRIVATE
    "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/xrServerEntities" "${CMAKE_SOURCE_DIR}/src/xrGame")
target_link_libraries(GrizzlyTests PRIVATE ${XRAY_PROGRAM_MODULES} xrVulkanImage xrVoxel)
target_compile_definitions(GrizzlyTests PRIVATE GRIZZLY_TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")

# These see a module from inside: its headers, its definitions.
set_source_files_properties(animation_tests.cpp PROPERTIES
    INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:xrRender,INCLUDE_DIRECTORIES>"
    COMPILE_DEFINITIONS "$<TARGET_PROPERTY:xrRender,COMPILE_DEFINITIONS>"
)

# The search for inputs that break a reader (fuzz/fuzz.h). GrizzlyFuzz holds the readers of the modules that link without
# the engine, GrizzlyFuzzGame those that need all of it.
if (XRAY_USE_ASAN)
    set(_base_modules xrAICore xrCDB xrContentSync xrCore xrMaterialSystem xrNet xrParticles xrScriptEngine xrServices
        xrSound xrVulkanImage xrVoxel)
    xray_guide_fuzzer(${XRAY_PROGRAM_MODULES} xrVulkanImage xrVoxel)
    foreach (_fuzzer GrizzlyFuzz GrizzlyFuzzGame)
        add_executable(${_fuzzer} EXCLUDE_FROM_ALL fuzz/fuzz.cpp fuzz/fuzz.h fuzz/main.cpp)
        target_include_directories(${_fuzzer} PRIVATE
            "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/xrServerEntities" "${CMAKE_SOURCE_DIR}/src/xrGame")
        target_compile_definitions(${_fuzzer} PRIVATE GRIZZLY_TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(${_fuzzer} PRIVATE clang_rt.fuzzer_MD-x86_64.lib dbghelp)
        target_link_options(${_fuzzer} PRIVATE /SUBSYSTEM:CONSOLE)
    endforeach()
    target_sources(GrizzlyFuzz PRIVATE fuzz/alone.cpp ${_fuzz_base})
    target_link_libraries(GrizzlyFuzz PRIVATE ${_base_modules})
    target_sources(GrizzlyFuzzGame PRIVATE ${_fuzz_game})
    target_link_libraries(GrizzlyFuzzGame PRIVATE ${XRAY_PROGRAM_MODULES} xrVulkanImage xrVoxel)
endif()
