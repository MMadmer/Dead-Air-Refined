# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# xrVulkanShader: the shader front of the Vulkan renderer - HLSL to SPIR-V through DXC, the reflection of SPIR-V
# modules and container v2 (docs/dead-air/vulkan-native/SHADERS.md). dxcompiler.dll is loaded at run time; no
# Direct3D header is used. Not yet added to the parent build (docs/dead-air/vulkan-native/PLAN.md, card S2).
add_library(xrVulkanShader STATIC)

target_sources(xrVulkanShader PRIVATE
    gvk_shader.h
    gvk_spirv_reflect.h
    gvk_spirv_reflect.cpp
    gvk_shader_container.h
    gvk_shader_container.cpp
    gvk_shader_compile.cpp
)

target_include_directories(xrVulkanShader
    PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_features(xrVulkanShader PUBLIC cxx_std_20)

target_compile_definitions(xrVulkanShader PRIVATE NOMINMAX)

set_target_properties(xrVulkanShader PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    UNITY_BUILD OFF
    FOLDER "Layers"
)
