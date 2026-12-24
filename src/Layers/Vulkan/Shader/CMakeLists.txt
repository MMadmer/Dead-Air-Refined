# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# xrVulkanShader: the shader front of the Vulkan renderer - HLSL to SPIR-V through DXC, the reflection of SPIR-V
# modules, container v2, and the permutations of a shader with their options, keys and pack
# (docs/dead-air/vulkan-native/SHADERS.md). dxcompiler.dll is loaded at run time; no Direct3D header is used.
add_library(xrVulkanShader STATIC)

target_sources(xrVulkanShader PRIVATE
    gvk_shader.h
    gvk_spirv_reflect.h
    gvk_spirv_reflect.cpp
    gvk_shader_container.h
    gvk_shader_container.cpp
    gvk_shader_compile.cpp
    gvk_shader_display.h
    gvk_shader_display.cpp
    gvk_shader_permutation.h
    gvk_shader_permutation.cpp
    gvk_shader_options.h
    gvk_shader_options.inl
    gvk_shader_options.cpp
)

target_include_directories(xrVulkanShader
    PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
)

# DXC's interface comes with the Windows SDK, elsewhere with DXC.
if (NOT WIN32)
    target_include_directories(xrVulkanShader SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/Externals/dxc/include/dxc")
endif()

target_compile_features(xrVulkanShader PUBLIC cxx_std_23)

set_target_properties(xrVulkanShader PROPERTIES
    UNITY_BUILD OFF
    FOLDER "Layers"
)
