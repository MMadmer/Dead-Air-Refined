include_guard()

if (NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The engine is built with MSVC for 64-bit Windows.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Nothing here is a module or imports std: no scan for them, and no std module built with a library's own flags.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_CXX_MODULE_STD OFF)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# One program: every library of the engine and of others is static, unless its own target says otherwise.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "The engine is one program" FORCE)

add_compile_definitions($<IF:$<CONFIG:Debug>,_DEBUG,NDEBUG>)

set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)

include(XRay.Compiler.MSVC)

if (XRAY_USE_ASAN)
    set(XRAY_COMPILE_OUTPUT_FOLDER "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
else()
    set(XRAY_COMPILE_OUTPUT_FOLDER "${CMAKE_SOURCE_DIR}/bin/x64/$<CONFIG>")
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${XRAY_COMPILE_OUTPUT_FOLDER}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${XRAY_COMPILE_OUTPUT_FOLDER}")
set(CMAKE_PDB_OUTPUT_DIRECTORY "${XRAY_COMPILE_OUTPUT_FOLDER}")

query_git_info(XRAY_GIT_SHA XRAY_GIT_BRANCH)
message(STATUS "Sources: ${XRAY_GIT_BRANCH} ${XRAY_GIT_SHA}")
