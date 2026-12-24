# The whole engine as one program. The modules are object libraries, linked in the order their statics are
# built: what a module's constructors use stands before it.
set(_program_sources
    Program.cpp
    Program.h
)
include("${CMAKE_SOURCE_DIR}/cmake/XRay.Program.cmake")

if (NOT WIN32)
    add_executable(xr_3da ${_program_sources} Platform/Linux/Main.cpp)
    target_include_directories(xr_3da PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_link_libraries(xr_3da PRIVATE ${XRAY_PROGRAM_MODULES})
    set_target_properties(xr_3da PROPERTIES OUTPUT_NAME "xrEngine")
    xray_stage_runtime(xr_3da)
    xray_split_symbols(xr_3da)
    return()
endif()

list(APPEND _program_sources
    Platform/Windows/Main.cpp
    Platform/Windows/as-invoker.manifest
    Platform/Windows/resource.rc
    Platform/Windows/stalker_cop.ico
)

# The resource compiler gets no dependency scanning, so a version bump would relink the
# executable while leaving the stale VERSIONINFO in place. Diagnostic reports key off it.
set_property(SOURCE Platform/Windows/resource.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/src/xrCore/ProductVersion.h")

set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT xr_3da)

# The Release program is laid out by a profile of the game at work: which branches are taken, what is called where, what
# hardly ever runs. xr_3da_counted is the same program with counters in it; tools/build/train_profile.ps1 plays with it and
# writes the profile. A tree without one builds the program as the compiler guesses it.
set(XRAY_PROFILE "${CMAKE_SOURCE_DIR}/build/profile/xrEngine.pgd")
set(_counts "${CMAKE_BINARY_DIR}/counted/Release/xrEngine.pgd")
cmake_path(NATIVE_PATH _counts _counts)

foreach (_program xr_3da xr_3da_counted)
    add_executable(${_program} WIN32 ${_program_sources})
    target_include_directories(${_program} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_link_libraries(${_program} PRIVATE ${XRAY_PROGRAM_MODULES})
    set_target_properties(${_program} PROPERTIES OUTPUT_NAME "xrEngine")
    # The address space of a thread's stack. A part of it is held back for the report of an overflow
    # (xrDebug::OnThreadSpawn).
    target_link_options(${_program} PRIVATE "/STACK:0x200000")
endforeach()

set_target_properties(xr_3da_counted PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/counted"
)
# (The fast counters: no interlocked additions and one set of them a function. With the exact ones a load on every core
# fought over the same lines of the cache for minutes.)
target_link_options(xr_3da_counted PRIVATE "/FASTGENPROFILE:PGD=${_counts}")

if (EXISTS "${XRAY_PROFILE}" AND NOT XRAY_USE_ASAN)
    # (The linker writes into the profile it reads: it gets a copy, or every build would link again.)
    set(_used "${CMAKE_BINARY_DIR}/xrEngine.pgd")
    cmake_path(NATIVE_PATH _used _used)
    add_custom_command(TARGET xr_3da PRE_LINK
        COMMAND "$<$<CONFIG:Release>:${CMAKE_COMMAND};-E;copy;${XRAY_PROFILE};${_used}>"
        COMMAND_EXPAND_LISTS VERBATIM
    )
    target_link_options(xr_3da PRIVATE "$<$<CONFIG:Release>:/USEPROFILE:PGD=${_used}>")
    set_property(TARGET xr_3da APPEND PROPERTY LINK_DEPENDS "$<$<CONFIG:Release>:${XRAY_PROFILE}>")
else()
    message(STATUS "Profile of the game at work: none, see tools/build/train_profile.ps1")
endif()

xray_stage_runtime(xr_3da)
