set(SDL_SHARED OFF CACHE BOOL "The engine links SDL3 into the program" FORCE)
set(SDL_STATIC ON CACHE BOOL "The engine links SDL3 into the program" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "Do not build the SDL3 test library" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "Do not install SDL3" FORCE)
# The engine takes windows, input and gamepads from SDL; it has renderers, sound and dialogs of its own.
foreach (_subsystem AUDIO CAMERA DIALOG GPU HAPTIC OPENGL OPENGLES RENDER TRAY)
    set(SDL_${_subsystem} OFF CACHE BOOL "Unused by the engine" FORCE)
endforeach()
unset(_subsystem)
# Where the system has more than one kind of window, SDL is what makes the surface of the one it opened.
if (WIN32)
    set(SDL_VULKAN OFF CACHE BOOL "The engine makes the surface itself" FORCE)
else()
    set(SDL_VULKAN ON CACHE BOOL "The surface of a window" FORCE)
endif()
add_subdirectory(SDL EXCLUDE_FROM_ALL)

set(MI_BUILD_SHARED OFF CACHE BOOL "Do not build the mimalloc shared library" FORCE)
set(MI_BUILD_STATIC ON CACHE BOOL "Build the mimalloc static library" FORCE)
set(MI_BUILD_OBJECT OFF CACHE BOOL "Do not build the mimalloc object library" FORCE)
set(MI_BUILD_TESTS OFF CACHE BOOL "Do not build mimalloc tests" FORCE)
# (Nothing reads its counters or its samples of who allocates.)
set(MI_STATS OFF CACHE STRING "No statistics" FORCE)
set(MI_PROFILE OFF CACHE STRING "No sampled profiling" FORCE)
set(MI_OVERRIDE OFF CACHE BOOL "Do not override the process allocator" FORCE)
add_subdirectory(mimalloc EXCLUDE_FROM_ALL)
add_library(mimalloc ALIAS mimalloc-static)

set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "Do not build zlib examples" FORCE)
set(ZLIB_BUILD_TESTING OFF CACHE BOOL "Do not build zlib tests" FORCE)
add_subdirectory(zlib EXCLUDE_FROM_ALL)

set(MINIZIP_BUILD_SHARED OFF CACHE BOOL "Do not build shared minizip" FORCE)
set(MINIZIP_BUILD_STATIC ON CACHE BOOL "Build static minizip" FORCE)
set(MINIZIP_BUILD_TESTING OFF CACHE BOOL "Do not build minizip tests" FORCE)
set(MINIZIP_INSTALL OFF CACHE BOOL "Do not install minizip" FORCE)
add_subdirectory(zlib/contrib/minizip EXCLUDE_FROM_ALL)

add_subdirectory(zstd)
add_subdirectory(jolt)

# (Windows has the libraries of AMD: cmake/XRay.Dependencies.Windows.cmake.)
if (NOT WIN32)
    add_subdirectory(fidelityfx-sdk)
endif()

add_subdirectory(LuaJIT-proj)
set(XRAY_USE_LUAJIT ON) # luabind asks
add_subdirectory(luabind)

add_subdirectory(imgui-proj)

# litehtml lays out the menu's community panel (src/xrGame/interface/ui/UICommunityPanel.cpp); static
set(LITEHTML_BUILD_TESTING OFF CACHE BOOL "Do not build litehtml tests" FORCE)
add_subdirectory(litehtml EXCLUDE_FROM_ALL)
set_target_properties(litehtml PROPERTIES XRAY_STRICT ON) # litehtml asks for this level itself

if (NOT TARGET xrLuabind)
    message(FATAL_ERROR
        "You probably have downloaded the sources as ZIP archive, you can't do that. Use git to clone the repository.\n"
        "Read the build instructions: https://github.com/MMadmer/Dead-Air-Refined"
    )
endif()
