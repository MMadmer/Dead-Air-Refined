# The kernels of a module (src/xrCore/Simd/Kernels.h): each file is compiled three times, for SSE2, AVX2 and AVX-512, and
# the program chooses by the processor it runs on. They stay out of link-time code generation, which could carry such an
# instruction into a function every processor runs.
#
#   xray_kernels(xrCDB Cull.kernels.cpp)
include_guard()

if (MSVC)
    set(XRAY_KERNEL_OPTIONS_avx2 /arch:AVX2)
    set(XRAY_KERNEL_OPTIONS_avx512 /arch:AVX512)
else()
    set(XRAY_KERNEL_OPTIONS_avx2 -mavx2 -mfma -mf16c -mbmi -mbmi2 -mlzcnt -mpopcnt)
    set(XRAY_KERNEL_OPTIONS_avx512 ${XRAY_KERNEL_OPTIONS_avx2} -mprefer-vector-width=512 -mavx512f -mavx512cd -mavx512bw -mavx512dq
        -mavx512vl -mavx512vbmi -mavx512vbmi2 -mavx512vnni -mavx512bitalg -mavx512vpopcntdq -mvpclmulqdq -mgfni)
endif()

function(xray_kernels target)
    set(kernels "${target}_kernels")
    add_library(${kernels} STATIC)
    foreach (source IN LISTS ARGN)
        cmake_path(ABSOLUTE_PATH source BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE OUTPUT_VARIABLE path)
        cmake_path(GET source STEM name)
        foreach (level base avx2 avx512)
            set(unit "${CMAKE_CURRENT_BINARY_DIR}/kernels/${name}.${level}.cpp")
            file(CONFIGURE OUTPUT "${unit}" CONTENT "#define XR_LEVEL ${level}\n#include \"${path}\"\n" @ONLY)
            target_sources(${kernels} PRIVATE "${unit}")
            set_source_files_properties("${unit}" PROPERTIES COMPILE_OPTIONS "${XRAY_KERNEL_OPTIONS_${level}}")
        endforeach()
    endforeach()
    target_include_directories(${kernels} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    set_target_properties(${kernels} PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF)
    target_link_libraries(${target} PUBLIC ${kernels})
    target_sources(${target} PRIVATE ${ARGN})
    set_source_files_properties(${ARGN} PROPERTIES HEADER_FILE_ONLY ON)
endfunction()
