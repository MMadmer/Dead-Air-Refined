# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# image_check: a stand-alone development tool, configured and built by hand in a scratch folder, never part of
# the engine's build. It compiles the library of src/Layers/Vulkan/Image and the parts of DirectXTex it is held
# against (the Windows imaging and graphics headers are allowed here, they are not in the library).
#
#   cmake -S tools/vulkan_native/image_check -B <scratch> -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build <scratch>
#   <scratch>/image_check.exe <folder with DDS files>
cmake_minimum_required(VERSION 3.20)
project(image_check LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(DXTEX "${REPO}/Externals/DirectXTex/DirectXTex")

add_subdirectory("${REPO}/src/Layers/Vulkan/Image" "${CMAKE_BINARY_DIR}/xrVulkanImage")

set(DXTEX_SOURCES
    BC.cpp BC4BC5.cpp BC6HBC7.cpp DirectXTexCompress.cpp DirectXTexConvert.cpp DirectXTexDDS.cpp
    DirectXTexFlipRotate.cpp DirectXTexHDR.cpp DirectXTexImage.cpp DirectXTexMipmaps.cpp DirectXTexMisc.cpp
    DirectXTexNormalMaps.cpp DirectXTexPMAlpha.cpp DirectXTexResize.cpp DirectXTexTGA.cpp DirectXTexUtil.cpp
    DirectXTexWIC.cpp)
list(TRANSFORM DXTEX_SOURCES PREPEND "${DXTEX}/")

add_library(dxtex_ref STATIC ${DXTEX_SOURCES})
target_include_directories(dxtex_ref PUBLIC "${DXTEX}" "${REPO}/Externals/DirectXMath/Inc")
target_compile_definitions(dxtex_ref PUBLIC _WIN32_WINNT=0x0A00 NOMINMAX WIN32_LEAN_AND_MEAN)
if (MSVC)
    target_compile_options(dxtex_ref PRIVATE /W1)
endif ()

add_executable(image_check main.cpp check_dds.cpp check_ktx2.cpp check_pixels.cpp check.h)
target_link_libraries(image_check PRIVATE xrVulkanImage dxtex_ref ole32 windowscodecs uuid)
