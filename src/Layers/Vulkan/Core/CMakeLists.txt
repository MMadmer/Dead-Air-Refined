# xrVulkanCore: the native Vulkan backend behind the gvk interfaces (gvk.h) the renderer uses. Linked
# statically into xrRender_R6.dll. vulkan-1.dll is loaded at runtime, so the module (a static import of
# the exe) still loads where Vulkan is absent. The Vulkan headers come with SDL (Externals/SDL).
add_library(xrVulkanCore STATIC)

target_sources(xrVulkanCore PRIVATE
    gvk.h
    gvk_format.h
    gvk_system.h
    gvk_types.h
    gvk_vertex.h
    vk_api.h
    vk_layer.h
    vk_loader.h
    vk_loader.cpp
    vk_infra.cpp
    vk_spirv.cpp
    vk_pipeline.cpp
    vk_prewarm.cpp
    vk_device.cpp
    vk_objects.cpp
    vk_context_state.cpp
    vk_context_ops.cpp
    vk_stream.h
    vk_stream.cpp
    vk_front.cpp
    vk_swapchain.cpp
    vk_native.cpp
    vk_raytracing.cpp
    vk_system.cpp
    ../../xrRender/present_pacing.h
    ../../xrRender/submit_fifo.h
)

target_include_directories(xrVulkanCore
    PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/Externals/SDL/src/video/khronos"
)

target_compile_features(xrVulkanCore PUBLIC cxx_std_20)

target_compile_definitions(xrVulkanCore PRIVATE NOMINMAX)

target_link_libraries(xrVulkanCore
    PUBLIC
    xrVulkanShader
    setupapi
)

set_target_properties(xrVulkanCore PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    # Anonymous-namespace helpers of the separate files must not meet in one unity source.
    UNITY_BUILD OFF
    FOLDER "Layers"
)
