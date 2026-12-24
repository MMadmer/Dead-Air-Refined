# LuaJIT, the scripts' virtual machine: upstream's msvcbuild.bat (nogc64 amalg static) as CMake targets, and what its
# Makefile does of the same on Linux. The engine keeps the 32-bit GC references of LuaJIT without GC64 (docs/dead-air/DEPENDENCIES.md).
set(LUAJIT_DIR "${CMAKE_SOURCE_DIR}/Externals/LuaJIT/src")
set(LUAJIT_GEN "${CMAKE_CURRENT_BINARY_DIR}")

# The changes the pinned revision does not hold yet (docs/dead-air/DEPENDENCIES.md), each told by a word it brings: a
# checkout without one is stopped here, and not by a linker or by a script that behaves differently.
function(luajit_has_change source word patch)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LUAJIT_DIR}/${source}")
    file(STRINGS "${LUAJIT_DIR}/${source}" _lines REGEX "${word}" LIMIT_COUNT 1)
    if (NOT _lines)
        message(FATAL_ERROR
            "Externals/LuaJIT lacks a change the engine is built with. In the root of the repository run:\n"
            "git -C Externals/LuaJIT apply ../../patches/${patch}.patch"
        )
    endif()
endfunction()
luajit_has_change(lj_bcdump.h BCDUMP_P_BITOP luajit-bitop-flag)
luajit_has_change(luajit_rolling.h luaJIT_gcspare luajit-gc-spare)

set(LUAJIT_DEFINITIONS LUAJIT_DISABLE_GC64 LUAJIT_TARGET=LUAJIT_ARCH_x64)
if (WIN32)
    list(APPEND LUAJIT_DEFINITIONS _CRT_SECURE_NO_DEPRECATE)
    set(LUAJIT_ASSEMBLER_FLAGS -LN -D WIN)
    set(LUAJIT_VM lj_vm.obj)
    set(LUAJIT_VM_MODE peobj)
else()
    list(APPEND LUAJIT_DEFINITIONS _FILE_OFFSET_BITS=64 _LARGEFILE_SOURCE LUAJIT_UNWIND_EXTERNAL)
    set(LUAJIT_ASSEMBLER_FLAGS)
    set(LUAJIT_VM lj_vm.S)
    set(LUAJIT_VM_MODE elfasm)
    enable_language(ASM)
endif()

# The host tools: a small Lua for the generators, and the program that writes the interpreter's object file.
add_executable(minilua EXCLUDE_FROM_ALL "${LUAJIT_DIR}/host/minilua.c")
target_compile_definitions(minilua PRIVATE _CRT_SECURE_NO_DEPRECATE)
if (UNIX)
    target_link_libraries(minilua PRIVATE m)
endif()

set(LUAJIT_BUILDVM_ARCH "${LUAJIT_GEN}/buildvm_arch.h")
set(LUAJIT_DASM "${LUAJIT_DIR}/../dynasm/dynasm.lua")
add_custom_command(OUTPUT "${LUAJIT_BUILDVM_ARCH}"
    COMMAND minilua "${LUAJIT_DASM}" ${LUAJIT_ASSEMBLER_FLAGS} -D JIT -D FFI -D ENDIAN_LE -D FPU -D P64
        -o "${LUAJIT_BUILDVM_ARCH}" "${LUAJIT_DIR}/vm_x86.dasc"
    DEPENDS minilua "${LUAJIT_DASM}" "${LUAJIT_DIR}/vm_x86.dasc"
    VERBATIM
)

# luajit.h carries upstream's rolling release number, the commit time of the checkout. A source tree without git
# history has it in .relver, and one that the git here cannot read (a worktree of another system) is told it.
find_package(Git QUIET)
if (NOT LUAJIT_RELVER AND GIT_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" show -s --format=%ct
        WORKING_DIRECTORY "${LUAJIT_DIR}"
        OUTPUT_VARIABLE LUAJIT_RELVER
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
endif()
if (NOT LUAJIT_RELVER MATCHES "^[0-9]+$" AND EXISTS "${LUAJIT_DIR}/../.relver")
    file(STRINGS "${LUAJIT_DIR}/../.relver" LUAJIT_RELVER LIMIT_COUNT 1)
endif()
if (NOT LUAJIT_RELVER MATCHES "^[0-9]+$")
    message(FATAL_ERROR "Cannot determine the LuaJIT rolling release number: neither git nor .relver has it.")
endif()
# Rewritten only on change, so a reconfigure does not rebuild the library.
file(CONFIGURE OUTPUT "${LUAJIT_GEN}/luajit_relver.txt" CONTENT "${LUAJIT_RELVER}\n" @ONLY)

add_custom_command(OUTPUT "${LUAJIT_GEN}/luajit.h"
    COMMAND minilua "${LUAJIT_DIR}/host/genversion.lua"
        "${LUAJIT_DIR}/luajit_rolling.h" "${LUAJIT_GEN}/luajit_relver.txt" "${LUAJIT_GEN}/luajit.h"
    DEPENDS minilua "${LUAJIT_DIR}/host/genversion.lua" "${LUAJIT_DIR}/luajit_rolling.h"
        "${LUAJIT_GEN}/luajit_relver.txt"
    VERBATIM
)

add_executable(buildvm EXCLUDE_FROM_ALL
    "${LUAJIT_DIR}/host/buildvm.c"
    "${LUAJIT_DIR}/host/buildvm_asm.c"
    "${LUAJIT_DIR}/host/buildvm_fold.c"
    "${LUAJIT_DIR}/host/buildvm_lib.c"
    "${LUAJIT_DIR}/host/buildvm_peobj.c"
    "${LUAJIT_BUILDVM_ARCH}"
    "${LUAJIT_GEN}/luajit.h"
)
target_include_directories(buildvm PRIVATE "${LUAJIT_GEN}" "${LUAJIT_DIR}" "${LUAJIT_DIR}/../dynasm")
target_compile_definitions(buildvm PRIVATE ${LUAJIT_DEFINITIONS})

set_target_properties(minilua buildvm PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${LUAJIT_GEN}/host/$<CONFIG>"
    PDB_OUTPUT_DIRECTORY "${LUAJIT_GEN}/host/$<CONFIG>"
    UNITY_BUILD OFF
    FOLDER "Externals/LuaJIT"
)

set(LUAJIT_LIBRARIES)
foreach (_library base math bit string table io os package debug jit ffi buffer)
    list(APPEND LUAJIT_LIBRARIES "${LUAJIT_DIR}/lib_${_library}.c")
endforeach()

function(luajit_generate output mode)
    add_custom_command(OUTPUT "${LUAJIT_GEN}/${output}"
        COMMAND buildvm -m ${mode} -o "${LUAJIT_GEN}/${output}" ${ARGN}
        DEPENDS buildvm ${ARGN}
        VERBATIM
    )
endfunction()

luajit_generate(${LUAJIT_VM} ${LUAJIT_VM_MODE})
luajit_generate(lj_bcdef.h bcdef ${LUAJIT_LIBRARIES})
luajit_generate(lj_ffdef.h ffdef ${LUAJIT_LIBRARIES})
luajit_generate(lj_libdef.h libdef ${LUAJIT_LIBRARIES})
luajit_generate(lj_recdef.h recdef ${LUAJIT_LIBRARIES})
luajit_generate(lj_folddef.h folddef "${LUAJIT_DIR}/lj_opt_fold.c")

# One amalgamated unit: the compiler inlines across the whole machine.
set(LUAJIT_SOURCES
    "${LUAJIT_DIR}/ljamalg.c"
    "${LUAJIT_GEN}/${LUAJIT_VM}"
    "${LUAJIT_GEN}/lj_bcdef.h"
    "${LUAJIT_GEN}/lj_ffdef.h"
    "${LUAJIT_GEN}/lj_libdef.h"
    "${LUAJIT_GEN}/lj_recdef.h"
    "${LUAJIT_GEN}/lj_folddef.h"
    "${LUAJIT_GEN}/luajit.h"
)
if (WIN32)
    set_source_files_properties("${LUAJIT_GEN}/${LUAJIT_VM}" PROPERTIES EXTERNAL_OBJECT ON GENERATED ON)
endif()

add_library(xrLuaJIT STATIC ${LUAJIT_SOURCES})

# The same machine as a library of its own, for the tools that run Lua without the game (tools/nq/run_lua.py,
# tools/qa/luajit-lowmem): cmake --build --preset windows-x64-release --target LuaJIT. Never shipped.
add_library(LuaJIT SHARED EXCLUDE_FROM_ALL ${LUAJIT_SOURCES})
target_compile_definitions(LuaJIT PRIVATE LUA_BUILD_AS_DLL)
set_target_properties(LuaJIT PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${XRAY_COMPILE_OUTPUT_FOLDER}/tools")
if (NOT WIN32)
    target_compile_options(xrLuaJIT PRIVATE
        "$<$<COMPILE_LANGUAGE:C>:SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/script_files.h\">")
endif()

foreach (_target xrLuaJIT LuaJIT)
    # The generated directory is public: lua.hpp includes luajit.h.
    target_include_directories(${_target} PUBLIC "${LUAJIT_DIR}" "${LUAJIT_GEN}")
    target_compile_definitions(${_target} PRIVATE ${LUAJIT_DEFINITIONS})
    if (MSVC)
        target_compile_options(${_target} PRIVATE $<$<NOT:$<CONFIG:Debug>>:/O2>)
    else()
        # (An error of a script goes through its frames as a C++ exception does.)
        target_compile_options(${_target} PRIVATE $<$<COMPILE_LANGUAGE:C>:-funwind-tables> -U_FORTIFY_SOURCE)
        target_link_libraries(${_target} PUBLIC m ${CMAKE_DL_LIBS})
    endif()
    set_target_properties(${_target} PROPERTIES UNITY_BUILD OFF FOLDER "Externals/LuaJIT")
endforeach()
