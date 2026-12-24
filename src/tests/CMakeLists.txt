# GrizzlyTests: the engine's own objects under test, without a window, a renderer or a game. A suite is a file
# <area>_tests.cpp of this folder. Not a part of the build of the game: cmake/XRay.Tests.cmake says how they are run.
include("${CMAKE_SOURCE_DIR}/cmake/XRay.Program.cmake")

file(GLOB _tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*_tests.cpp")
add_executable(GrizzlyTests EXCLUDE_FROM_ALL check.h main.cpp ${_tests}
    physics_stage.cpp physics_stage.h
    sound/SoundMeter.cpp sound/SoundMeter.h sound/SoundScene.cpp sound/SoundScene.h)
target_include_directories(GrizzlyTests PRIVATE
    "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/xrServerEntities" "${CMAKE_SOURCE_DIR}/src/xrGame")
target_link_libraries(GrizzlyTests PRIVATE ${XRAY_PROGRAM_MODULES})
target_compile_definitions(GrizzlyTests PRIVATE GRIZZLY_TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")

# These see a module from inside: its headers, its definitions.
set_source_files_properties(animation_tests.cpp PROPERTIES
    INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:xrRender,INCLUDE_DIRECTORIES>"
    COMPILE_DEFINITIONS "$<TARGET_PROPERTY:xrRender,COMPILE_DEFINITIONS>"
)
