include_guard()

foreach (_language C CXX)
    set(CMAKE_${_language}_FLAGS_DEBUG "-O0")
    set(CMAKE_${_language}_FLAGS_DEV "-O2")
    set(CMAKE_${_language}_FLAGS_RELEASE "-O3")
endforeach()

# The program is compiled for any x64 processor (PROJECT_RULES.md): no -march.
add_compile_options(
    -g # debug information in every configuration
    # The code is written for a compiler that reads memory as any type and lets a signed number run over.
    -fno-strict-aliasing
    -fwrapv
    # One sequence of roundings, whatever the instructions of the processor: a multiplication and an addition stay two.
    -ffp-contract=off
    -Wall
    $<$<COMPILE_LANGUAGE:CXX>:-Wno-overloaded-virtual>
    -Wno-unknown-pragmas # the ones that name warnings of MSVC
    $<$<CONFIG:Release>:-ffunction-sections> $<$<CONFIG:Release>:-fdata-sections> # what the linker drops one by one
)

option(XRAY_USE_ASAN "Use AddressSanitizer" OFF)
if (XRAY_USE_ASAN)
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF)
endif()

# (The names of the program's functions are there for the stack of a crash report.)
add_link_options(-fuse-ld=lld -rdynamic $<$<CONFIG:Release>:-Wl,--gc-sections,--icf=safe>)

# The library of C++ goes with the programs: a system of a player has the one of its own compiler, which may be older. Its names
# stay inside of them, for what they load brings its own.
if (NOT XRAY_USE_ASAN)
    add_link_options($<$<LINK_LANGUAGE:CXX>:-static-libstdc++> -static-libgcc -Wl,--exclude-libs,libstdc++.a:libgcc.a:libgcc_eh.a)
endif()

# A Release program ships without its debug information, which lies beside it as <file>.debug: a debugger finds it by the link.
function(xray_split_symbols target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "$<$<CONFIG:Release>:${CMAKE_OBJCOPY};--only-keep-debug;$<TARGET_FILE:${target}>;$<TARGET_FILE:${target}>.debug>"
        COMMAND "$<$<CONFIG:Release>:${CMAKE_OBJCOPY};--strip-debug;--add-gnu-debuglink=$<TARGET_FILE:${target}>.debug;$<TARGET_FILE:${target}>>"
        COMMAND_EXPAND_LISTS VERBATIM
    )
endfunction()
