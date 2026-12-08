# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# Stand-alone check of src/Layers/Vulkan/Core/gvk_simd.h against DirectXMath. Not part of the engine's build.
#   cmake -S tools/vulkan_native/simd_check -B <scratch>/build -G Ninja -DCMAKE_BUILD_TYPE=Release
# The flags are those of the engine's Release build (cmake/XRay.Compiler.MSVC.cmake: no /arch, no /fp); GVK_ARCH
# adds an /arch: switch to check the AVX and AVX2 forms as well.
cmake_minimum_required(VERSION 3.20)
project(gvk_simd_check LANGUAGES CXX)

set(GVK_ARCH "" CACHE STRING "Value of /arch: to add (AVX, AVX2), empty for the engine's own flags")

get_filename_component(GVK_REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)

add_executable(simd_check main.cpp)
target_compile_features(simd_check PRIVATE cxx_std_20)
target_include_directories(simd_check PRIVATE
    "${GVK_REPO}/Externals/DirectXMath/Inc"
    "${GVK_REPO}/src/Layers/Vulkan/Core")
target_compile_options(simd_check PRIVATE /W3 /EHsc /O2 /Ob2)
target_compile_definitions(simd_check PRIVATE NDEBUG)
if (GVK_ARCH)
    target_compile_options(simd_check PRIVATE /arch:${GVK_ARCH})
endif()
