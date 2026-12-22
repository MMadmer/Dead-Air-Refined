# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# The image library of the Vulkan renderer: DDS reading and writing, pixel conversion, mips, BC1, PNG, JPEG
# and TGA, with no Windows imaging component. Standalone: a parent adds this directory with add_subdirectory.
cmake_minimum_required(VERSION 3.20)

if (NOT TARGET xrVulkanImage)
    add_library(xrVulkanImage STATIC
        gvk_image.h
        gvk_pixels.h
        gvk_format.cpp
        gvk_pixels.cpp
        gvk_dds.cpp
        gvk_ktx2.cpp
        gvk_mips.cpp
        gvk_bc.cpp
        gvk_image_write.cpp)

    target_compile_features(xrVulkanImage PUBLIC cxx_std_23)
    target_include_directories(xrVulkanImage
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../../Externals/stb)
endif ()
