include_guard()

# The engine is built for x64 with MSVC on Windows and with Clang on Linux. What a compiler is told is in the file of the
# compiler; what a system brings is in the file of the system (XRay.Dependencies.<system>.cmake).
if (WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    set(_compiler MSVC)
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(_compiler Clang)
endif()
if (NOT _compiler OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|x86_64)$")
    message(FATAL_ERROR "The engine is built with MSVC for 64-bit Windows, or with Clang for 64-bit Linux.")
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

# (For every module or for none: MSVC's linker calls a virtual function directly when it sees no override of it, and it does
# not see one in a module compiled apart. docs/dead-air/DEPENDENCIES.md, "Build policy".)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)

include(XRay.Compiler.${_compiler})
unset(_compiler)

if (WIN32 AND NOT XRAY_USE_ASAN)
    set(XRAY_COMPILE_OUTPUT_FOLDER "${CMAKE_SOURCE_DIR}/bin/x64/$<CONFIG>")
else()
    set(XRAY_COMPILE_OUTPUT_FOLDER "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${XRAY_COMPILE_OUTPUT_FOLDER}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${XRAY_COMPILE_OUTPUT_FOLDER}")
set(CMAKE_PDB_OUTPUT_DIRECTORY "${XRAY_COMPILE_OUTPUT_FOLDER}")

query_git_info(XRAY_GIT_SHA XRAY_GIT_BRANCH XRAY_GIT_DATE)
message(STATUS "Sources: ${XRAY_GIT_BRANCH} ${XRAY_GIT_SHA}")
