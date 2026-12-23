# The Vulkan renderer module (docs/dead-air/vulkan-native/ARCHITECTURE.md section 4). Its sources are the
# render sources forked by tools/vulkan_native/fork_tree.py with every branch of another interface resolved;
# sources.cmake is that script's list. The core it renders through is xrVulkanCore (Core/); its shaders are compiled,
# reflected and stored by xrVulkanShader (Shader/), and no Direct3D compiler or reflection is linked.
add_subdirectory(Core)
# The shader front (HLSL to SPIR-V, reflection, the shader container) and the image library.
add_subdirectory(Shader)
add_subdirectory(Image)

add_library(xrRender OBJECT)

include(sources.cmake)
target_sources(xrRender PRIVATE ${XRAY_RENDER_VK_SOURCES})

target_include_directories(xrRender
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Module"
    "${CMAKE_CURRENT_SOURCE_DIR}/Deferred"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/Deferred/Base"
    "${CMAKE_SOURCE_DIR}/Externals/imgui"
    "${CMAKE_SOURCE_DIR}/sdk/include"
    "${CMAKE_SOURCE_DIR}/sdk/include/nvapi"
)

target_link_libraries(xrRender
    PRIVATE
    xrCore
    xrCDB
    xrEngine
    xrMaterialSystem
    xrParticles
    xrScriptEngine
    AMD::FidelityFXAPI
    Intel::XeSS
    NVIDIA::Streamline
    NVIDIA::NvAPI
    xrVulkanCore
    xrVulkanShader
    xrVulkanImage
    dwmapi
    gdi32
)

target_precompile_headers(xrRender
    PRIVATE
    Module/stdafx.h
)

unset(XRAY_RENDER_VK_SOURCES)
