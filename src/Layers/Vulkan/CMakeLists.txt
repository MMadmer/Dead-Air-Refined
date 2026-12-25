# The Vulkan renderer module (docs/dead-air/vulkan-native/ARCHITECTURE.md section 4); sources.cmake lists its sources. The
# core it renders through is xrVulkanCore (Core/); its shaders are compiled, reflected and stored by xrVulkanShader
# (Shader/), and no Direct3D compiler or reflection is linked.
add_subdirectory(Core)
# The shader front (HLSL to SPIR-V, reflection, the shader container) and the image library.
add_subdirectory(Shader)
add_subdirectory(Image)

add_library(xrRender OBJECT)

include(sources.cmake)
target_sources(xrRender PRIVATE ${XRAY_RENDER_VK_SOURCES} ${XRAY_RENDER_VK_PLATFORM_SOURCES})
# The words of the systems' and the vendors' headers stay in the file that takes them.
set_source_files_properties(${XRAY_RENDER_VK_PLATFORM_SOURCES} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

target_include_directories(xrRender
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Module"
    "${CMAKE_CURRENT_SOURCE_DIR}/Deferred"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/Deferred/Base"
    "${CMAKE_SOURCE_DIR}/Externals/imgui"
    "${CMAKE_SOURCE_DIR}/sdk/include"
)

target_link_libraries(xrRender
    PRIVATE
    AMD::FidelityFXAPI
    xrCore
    xrCDB
    xrEngine
    xrMaterialSystem
    xrParticles
    xrScriptEngine
    xrVulkanCore
    xrVulkanShader
    xrVulkanImage
)
if (WIN32)
    target_include_directories(xrRender PRIVATE "${CMAKE_SOURCE_DIR}/sdk/include/nvapi")
    target_link_libraries(xrRender PRIVATE Intel::XeSS NVIDIA::Streamline NVIDIA::NvAPI)
else()
    target_link_libraries(xrRender PRIVATE NVIDIA::NGX)
endif()

target_precompile_headers(xrRender
    PRIVATE
    Module/stdafx.h
)

unset(XRAY_RENDER_VK_SOURCES)
unset(XRAY_RENDER_VK_PLATFORM_SOURCES)
