# xrEngine.exe: the whole engine as one program. The modules are object libraries, linked in the order their statics are
# built: what a module's constructors use stands before it.
set(_program_sources
    entry_point.cpp
    resource.h
    resource.rc
    stalker_cop.ico
    stdafx.h
    as-invoker.manifest
)

# The resource compiler gets no dependency scanning, so a version bump would relink the
# executable while leaving the stale VERSIONINFO in place. Diagnostic reports key off it.
set_property(SOURCE resource.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/src/xrCore/ProductVersion.h")

set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT xr_3da)

set(_program_modules
    xrCore
    xrCDB
    xrMaterialSystem
    xrSound
    xrScriptEngine
    xrEngine
    xrParticles
    xrPhysics
    xrAICore
    xrUICore
    xrRender
    xrGame
    xrContentSync
)

# The Release program is laid out by a profile of the game at work: which branches are taken, what is called where, what
# hardly ever runs. xr_3da_counted is the same program with counters in it; tools/build/train_profile.ps1 plays with it and
# writes the profile. A tree without one builds the program as the compiler guesses it.
set(XRAY_PROFILE "${CMAKE_SOURCE_DIR}/build/profile/xrEngine.pgd")
cmake_path(NATIVE_PATH XRAY_PROFILE _profile)
set(_counts "${CMAKE_BINARY_DIR}/counted/Release/xrEngine.pgd")
cmake_path(NATIVE_PATH _counts _counts)

foreach (_program xr_3da xr_3da_counted)
    add_executable(${_program} WIN32 ${_program_sources})
    target_include_directories(${_program} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_link_libraries(${_program} PRIVATE ${_program_modules})
    set_target_properties(${_program} PROPERTIES OUTPUT_NAME "xrEngine")
endforeach()

set_target_properties(xr_3da_counted PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/counted"
)
target_link_options(xr_3da_counted PRIVATE "/GENPROFILE:PGD=${_counts}")

if (EXISTS "${XRAY_PROFILE}")
    target_link_options(xr_3da PRIVATE "$<$<CONFIG:Release>:/USEPROFILE:PGD=${_profile}>")
    set_property(TARGET xr_3da APPEND PROPERTY LINK_DEPENDS "$<$<CONFIG:Release>:${XRAY_PROFILE}>")
else()
    message(STATUS "Profile of the game at work: none, see tools/build/train_profile.ps1")
endif()

xray_stage_windows_runtime(xr_3da)
