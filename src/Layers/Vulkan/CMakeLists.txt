# The Vulkan renderer module (docs/dead-air/vulkan-native/ARCHITECTURE.md section 4). Its sources are the
# render sources forked by tools/vulkan_native/fork_tree.py with every branch of another interface resolved;
# sources.cmake is that script's list. The core it renders through is xrVulkanCore (Core/); xrD3D12 is linked for its DXC
# service and the DXIL reflection the constant tables are built from, and d3d12.dll is never loaded here.
add_subdirectory(Core)
# The shader front (HLSL to SPIR-V, reflection, the shader container) and the image library.
add_subdirectory(Shader)
add_subdirectory(Image)

add_library(xrRenderPC_R6)

include(sources.cmake)
target_sources(xrRenderPC_R6 PRIVATE ${XRAY_RENDER_VK_SOURCES})

target_include_directories(xrRenderPC_R6
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Module"
    "${CMAKE_CURRENT_SOURCE_DIR}/Deferred"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/Deferred/Base"
    "${CMAKE_SOURCE_DIR}/Externals/imgui"
    "${CMAKE_SOURCE_DIR}/Externals/OpenAutomate/inc"
    "${CMAKE_SOURCE_DIR}/Externals/AGS_SDK"
    "${CMAKE_SOURCE_DIR}/sdk/include"
    "${CMAKE_SOURCE_DIR}/sdk/include/DirectXMesh"
    "${CMAKE_SOURCE_DIR}/sdk/include/nvapi"
)

target_link_libraries(xrRenderPC_R6
    PRIVATE
    xrCore
    xrCDB
    xrEngine
    xrMaterialSystem
    xrParticles
    xrScriptEngine
    xrAPI
    xrMiscMath
    DirectXMath
    DirectXTex
    NVIDIA::NvAPI
    AMD::AGS
    AMD::FidelityFXAPI
    Intel::XeSS
    NVIDIA::Streamline
    xrVulkanCore
    xrVulkanShader
    xrVulkanImage
    xrD3D12
    d3dcompiler
    dxguid
    dwmapi
    gdi32
    Microsoft::DirectStorageHeaders
)

target_compile_definitions(xrRenderPC_R6
    PRIVATE
    XRRENDER_R6_EXPORTS
    RENDER_NAMESPACE=render_r6
)

set_target_properties(xrRenderPC_R6 PROPERTIES
    OUTPUT_NAME "xrRender_R6"
    PREFIX ""
)

target_precompile_headers(xrRenderPC_R6
    PRIVATE
    Module/stdafx.h
)

if (BUILD_SHARED_LIBS)
    install(TARGETS xrRenderPC_R6 LIBRARY
        DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    )
endif()

unset(XRAY_RENDER_VK_SOURCES)
