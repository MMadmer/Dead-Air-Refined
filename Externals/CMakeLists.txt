set(SDL_SHARED ON CACHE BOOL "Build the shared SDL3 library" FORCE)
set(SDL_STATIC OFF CACHE BOOL "Do not build the unused static SDL3 library" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "Do not build the SDL3 test library" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "Do not install SDL3" FORCE)
# The engine takes windows, input and gamepads from SDL; it has renderers, sound and dialogs of its own.
foreach (_subsystem AUDIO CAMERA DIALOG GPU HAPTIC OPENGL OPENGLES RENDER TRAY VULKAN)
    set(SDL_${_subsystem} OFF CACHE BOOL "Unused by the engine" FORCE)
endforeach()
unset(_subsystem)
add_subdirectory(SDL EXCLUDE_FROM_ALL)

set(MI_BUILD_SHARED OFF CACHE BOOL "Do not build the mimalloc shared library" FORCE)
set(MI_BUILD_STATIC ON CACHE BOOL "Build the mimalloc static library" FORCE)
set(MI_BUILD_OBJECT OFF CACHE BOOL "Do not build the mimalloc object library" FORCE)
set(MI_BUILD_TESTS OFF CACHE BOOL "Do not build mimalloc tests" FORCE)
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

if (XRAY_USE_LUAJIT)
    if (WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(LUAJIT_DISABLE_GC64 ON CACHE BOOL "Preserve the engine's x64 LuaJIT ABI" FORCE)
    endif()
    add_subdirectory(LuaJIT-proj)
else()
    find_package(Lua51 REQUIRED)
endif()

add_subdirectory(luabind)
set_target_properties(xrLuabind PROPERTIES OUTPUT_NAME "luabind")
add_subdirectory(xrLuaFix)
add_subdirectory(OPCODE)
add_subdirectory(ode)

# Silence all warnings for external libraries
add_compile_options(${XRAY_DISABLE_WARNINGS})

add_subdirectory(GameSpy)
add_subdirectory(imgui-proj)

# litehtml lays out the menu's community panel (xrGame ui/UICommunityPanel); static
set(_xray_build_shared_libs "${BUILD_SHARED_LIBS}")
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build litehtml as a static library" FORCE)
set(LITEHTML_BUILD_TESTING OFF CACHE BOOL "Do not build litehtml tests" FORCE)
add_subdirectory(litehtml EXCLUDE_FROM_ALL)
set(BUILD_SHARED_LIBS "${_xray_build_shared_libs}" CACHE BOOL "Build engine libraries as shared libraries" FORCE)
unset(_xray_build_shared_libs)

if (NOT TARGET xrLuabind)
    message(FATAL_ERROR
        "You probably have downloaded the sources as ZIP archive, you can't do that. Use git to clone the repository.\n"
        "Read the build instructions: https://github.com/MMadmer/Dead-Air-Refined"
    )
endif()
