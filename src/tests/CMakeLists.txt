# GrizzlyTests: the engine's own objects under test, without a window, a renderer or a game. A suite is a file
# <area>_tests.cpp of this folder. Not a part of the build of the game: cmake/XRay.Tests.cmake says how they are run.
include("${CMAKE_SOURCE_DIR}/cmake/XRay.Program.cmake")

if (WIN32)
    file(GLOB _tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*_tests.cpp")
    list(APPEND _tests physics_stage.cpp physics_stage.h sound/SoundMeter.cpp sound/SoundMeter.h sound/SoundScene.cpp sound/SoundScene.h)
    file(GLOB _fuzz_base CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/base/*.cpp")
    file(GLOB _fuzz_game CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/game/*.cpp")
    list(APPEND _tests fuzz/fuzz.cpp fuzz/fuzz.h ${_fuzz_base} ${_fuzz_game})
    set(_foreign_readers xrVulkanImage xrVulkanShader xrVoxel) # what the program itself reaches through other modules

    # These see a module from inside: its headers, its definitions.
    set_source_files_properties(animation_tests.cpp PROPERTIES
        INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:xrRender,INCLUDE_DIRECTORIES>"
        COMPILE_DEFINITIONS "$<TARGET_PROPERTY:xrRender,COMPILE_DEFINITIONS>"
    )
    set_source_files_properties(sound_feed_tests.cpp PROPERTIES
        INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:xrSound,INCLUDE_DIRECTORIES>"
        COMPILE_DEFINITIONS "$<TARGET_PROPERTY:xrSound,COMPILE_DEFINITIONS>"
    )
else()
    # The suites of the modules that are built here.
    set(_tests
        assets_tests.cpp
        card_tests.cpp
        clock_tests.cpp
        codepage_tests.cpp
        collider_tests.cpp
        configs_tests.cpp
        cooked_tests.cpp
        core_tests.cpp
        files_tests.cpp
        hitches_tests.cpp
        image_tests.cpp
        ini_tests.cpp
        jobs_tests.cpp
        kernel_tests.cpp
        layers_tests.cpp
        limbs_tests.cpp
        log_tests.cpp
        luadata_tests.cpp
        modules_tests.cpp
        mover_tests.cpp
        net_tests.cpp
        packet_tests.cpp
        protect_tests.cpp
        random_tests.cpp
        readers_tests.cpp
        rules_tests.cpp
        sampler_tests.cpp
        scratch_tests.cpp
        spatial_tests.cpp
        staging_tests.cpp
        strings_tests.cpp
        video_tests.cpp
        volume_tests.cpp
        xms_tests.cpp
    )
    set_property(GLOBAL PROPERTY GRIZZLY_TESTS_SUITES ${_tests})
    list(APPEND _tests without_engine.cpp ../xrEngine/perlin.cpp ../xrEngine/VideoTexels.cpp ../xrParticles/noise.cpp)
endif()
add_executable(GrizzlyTests EXCLUDE_FROM_ALL check.h rule_cases.h main.cpp ${_tests})
target_include_directories(GrizzlyTests PRIVATE
    "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/xrServerEntities" "${CMAKE_SOURCE_DIR}/src/xrGame")
target_link_libraries(GrizzlyTests PRIVATE ${XRAY_PROGRAM_MODULES} ${_foreign_readers})
if (WIN32)
    # The crash suite opens the reports, the film suite makes a Theora film.
    target_link_libraries(GrizzlyTests PRIVATE MINIZIP::minizipstatic ZLIB::ZLIBSTATIC Ogg::Ogg Theora::Theora)
    target_link_options(GrizzlyTests PRIVATE "/STACK:0x200000") # what the program has
    # The mixer lies beside the program: the system has a library of the same name that lacks what the engine needs.
    add_custom_command(TARGET GrizzlyTests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:OpenAL::OpenAL>" "$<TARGET_FILE_DIR:GrizzlyTests>"
        VERBATIM
    )
endif()
target_compile_definitions(GrizzlyTests PRIVATE GRIZZLY_TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")

# The search for inputs that break a reader (fuzz/fuzz.h). GrizzlyFuzz holds the readers of the modules that link without
# the engine, GrizzlyFuzzGame those that need all of it.
if (WIN32 AND XRAY_USE_ASAN)
    set(_base_modules xrAICore xrCDB xrContentSync xrCore xrMaterialSystem xrNet xrParticles xrScriptEngine xrServices
        xrSound xrVulkanImage xrVoxel)
    xray_guide_fuzzer(${XRAY_PROGRAM_MODULES} xrVulkanImage xrVoxel)
    foreach (_fuzzer GrizzlyFuzz GrizzlyFuzzGame)
        add_executable(${_fuzzer} EXCLUDE_FROM_ALL fuzz/fuzz.cpp fuzz/fuzz.h fuzz/main.cpp)
        target_include_directories(${_fuzzer} PRIVATE
            "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/xrServerEntities" "${CMAKE_SOURCE_DIR}/src/xrGame")
        target_compile_definitions(${_fuzzer} PRIVATE GRIZZLY_TESTS_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(${_fuzzer} PRIVATE clang_rt.fuzzer_MD-x86_64.lib)
        target_link_options(${_fuzzer} PRIVATE /SUBSYSTEM:CONSOLE)
    endforeach()
    target_sources(GrizzlyFuzz PRIVATE without_engine.cpp ${_fuzz_base})
    target_link_libraries(GrizzlyFuzz PRIVATE ${_base_modules})
    target_sources(GrizzlyFuzzGame PRIVATE ${_fuzz_game})
    target_link_libraries(GrizzlyFuzzGame PRIVATE ${XRAY_PROGRAM_MODULES} xrVulkanImage xrVoxel)
endif()
