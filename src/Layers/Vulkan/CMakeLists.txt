# The Vulkan renderer module (docs/dead-air/vulkan-native/ARCHITECTURE.md section 4); sources.cmake lists its sources. The
# core it renders through is xrVulkanCore (Core/); its shaders are compiled, reflected and stored by xrVulkanShader
# (Shader/), and no Direct3D compiler or reflection is linked.
add_subdirectory(Core)
# The shader front (HLSL to SPIR-V, reflection, the shader container) and the image library.
add_subdirectory(Shader)
add_subdirectory(Image)

include(sources.cmake)

# A layer of the renderer is a module of its own with a precompiled header of its own: what stands above it is not in its
# reach (docs/dead-air/ENGINE_ARCHITECTURE.md, section 1).
function(xray_render_layer target folder)
    add_library(${target} OBJECT)
    target_sources(${target} PRIVATE ${ARGN})
    target_include_directories(${target}
        PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/${folder}"
        "${CMAKE_SOURCE_DIR}/src"
        "${CMAKE_SOURCE_DIR}/Externals/imgui"
        "${CMAKE_SOURCE_DIR}/sdk/include"
    )
    target_link_libraries(${target}
        PRIVATE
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
    target_precompile_headers(${target} PRIVATE ${folder}/stdafx.h)
endfunction()

xray_render_layer(xrRenderBackend Backend ${XRAY_RENDER_BACKEND_SOURCES})
xray_render_layer(xrRenderScene Render ${XRAY_RENDER_SCENE_SOURCES})
xray_render_layer(xrRender Deferred ${XRAY_RENDER_FRAME_SOURCES} ${XRAY_RENDER_VK_PLATFORM_SOURCES})
target_include_directories(xrRender PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Deferred/Base")
# The words of the systems' and the vendors' headers stay in the file that takes them.
set_source_files_properties(${XRAY_RENDER_VK_PLATFORM_SOURCES} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
# AMD's FSR: the DLL on Windows, a library built from its sources elsewhere.
target_link_libraries(xrRender PRIVATE AMD::FidelityFXAPI)
if (WIN32)
    target_include_directories(xrRender PRIVATE "${CMAKE_SOURCE_DIR}/sdk/include/nvapi")
    target_link_libraries(xrRender PRIVATE Intel::XeSS NVIDIA::Streamline NVIDIA::NvAPI)
else()
    target_link_libraries(xrRender PRIVATE NVIDIA::NGX)
endif()

unset(XRAY_RENDER_BACKEND_SOURCES)
unset(XRAY_RENDER_SCENE_SOURCES)
unset(XRAY_RENDER_FRAME_SOURCES)
unset(XRAY_RENDER_VK_PLATFORM_SOURCES)
