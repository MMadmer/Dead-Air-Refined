# GrizzlyTests: the engine's own objects under test, without a window, a renderer or a game. A suite is a file
# <area>_tests.cpp of this folder. Not a part of the build of the game: cmake --build ... --target GrizzlyTests.
include("${CMAKE_SOURCE_DIR}/cmake/XRay.Program.cmake")

if (WIN32)
    file(GLOB _tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*_tests.cpp")
    list(APPEND _tests sound/SoundMeter.cpp sound/SoundMeter.h sound/SoundScene.cpp sound/SoundScene.h)
else()
    # The suites of the modules that are built here.
    set(_tests
        clock_tests.cpp
        codepage_tests.cpp
        core_tests.cpp
        files_tests.cpp
        hitches_tests.cpp
        image_tests.cpp
        ini_tests.cpp
        kernel_tests.cpp
        random_tests.cpp
        readers_tests.cpp
        spatial_tests.cpp
        strings_tests.cpp

        without_engine.cpp
        ../xrEngine/perlin.cpp
        ../xrParticles/noise.cpp
    )
endif()
add_executable(GrizzlyTests EXCLUDE_FROM_ALL check.h main.cpp ${_tests})
target_include_directories(GrizzlyTests PRIVATE "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/xrServerEntities")
target_link_libraries(GrizzlyTests PRIVATE ${XRAY_PROGRAM_MODULES})
target_compile_definitions(GrizzlyTests PRIVATE GRIZZLY_TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")

if (TARGET xrRender)
    # These see a module from inside: its headers, its definitions.
    set_source_files_properties(animation_tests.cpp PROPERTIES
        INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:xrRender,INCLUDE_DIRECTORIES>"
        COMPILE_DEFINITIONS "$<TARGET_PROPERTY:xrRender,COMPILE_DEFINITIONS>"
    )
endif()
