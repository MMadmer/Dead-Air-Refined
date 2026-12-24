# A program that runs without the game's files - out of a temporary folder, or in place of files that are being replaced -
# carries the C runtime in itself, and what it links has to be compiled for that runtime. xray_alone(<library>) adds
# <library>_alone: the same sources with the same options, for a program of that kind. LINK names what it links, a library of
# this tree by its own second build.
include_guard()

function(xray_alone library)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "LINK")
    get_target_property(folder ${library} SOURCE_DIR)
    get_target_property(listed ${library} SOURCES)
    set(sources "")
    foreach (source IN LISTS listed)
        if (source MATCHES "\\.(c|cpp)$")
            cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY "${folder}")
            list(APPEND sources "${source}")
        endif()
    endforeach()

    add_library(${library}_alone STATIC EXCLUDE_FROM_ALL ${sources})
    foreach (property COMPILE_DEFINITIONS COMPILE_OPTIONS INCLUDE_DIRECTORIES
            INTERFACE_COMPILE_DEFINITIONS INTERFACE_INCLUDE_DIRECTORIES)
        set_property(TARGET ${library}_alone PROPERTY ${property} "$<TARGET_PROPERTY:${library},${property}>")
    endforeach()
    target_link_libraries(${library}_alone PUBLIC ${arg_LINK})
    xray_runs_alone(${library}_alone)
endfunction()

function(xray_runs_alone target)
    set_target_properties(${target} PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endfunction()
