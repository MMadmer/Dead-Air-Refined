# AddressSanitizer: the preset windows-x64-asan, a tree of its own (build/asan) with its programs in it.
#   cmake --preset windows-x64-asan
#   cmake --build --preset windows-x64-asan        the tests and the fuzzers: src/tests/fuzz, tools/qa/fuzz.py
include_guard()

option(XRAY_USE_ASAN "Everything is built with AddressSanitizer: use the preset windows-x64-asan" OFF)

if (XRAY_USE_ASAN)
    # It goes with no link-time code generation, no incremental link and no profile, and it sees the allocations of the
    # system's heap alone (XRay.Dependencies.cmake).
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/fsanitize=address>)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF)
    set(CMAKE_EXE_LINKER_FLAGS_DEV "/INCREMENTAL:NO")
    set(CMAKE_SHARED_LINKER_FLAGS_DEV "/INCREMENTAL:NO")

    # The runtime is a library beside the compiler: the programs of the tree find it in their own folder.
    cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH _tools)
    file(GLOB _runtime "${_tools}/clang_rt.asan_*dynamic-x86_64.dll")
    if (NOT _runtime)
        message(FATAL_ERROR "AddressSanitizer is a component of Visual Studio that is not installed here.")
    endif()
    file(COPY ${_runtime} DESTINATION "${CMAKE_BINARY_DIR}/bin/Dev")
    # What stands in for the fuzzer in a program without one.
    add_link_options(/DEFAULTLIB:sancov.lib)
endif()

# The modules that read foreign files count which of their code has run: the fuzzer keeps the inputs that reach more of it.
function(xray_guide_fuzzer)
    foreach (target IN LISTS ARGN)
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/fsanitize-coverage=edge>
            $<$<COMPILE_LANGUAGE:CXX>:/fsanitize-coverage=inline-8bit-counters>
            $<$<COMPILE_LANGUAGE:CXX>:/fsanitize-coverage=trace-cmp>
            $<$<COMPILE_LANGUAGE:CXX>:/fsanitize-coverage=trace-div>)
    endforeach()
endfunction()
