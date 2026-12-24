# xrVulkanCore: the native Vulkan backend behind the gvk interfaces (gvk.h) the renderer uses. vulkan-1.dll is loaded
# at run time, so the program starts where Vulkan is absent and says so. The Vulkan headers are the vendored Khronos
# Vulkan-Headers (Externals/Vulkan-Headers), published to every target that links the core.
add_library(xrVulkanCore STATIC)

target_sources(xrVulkanCore PRIVATE
    constant_sets.h
    descriptor_sets.h
    gvk.h
    gvk_format.h
    gvk_pass.h
    gvk_result.h
    gvk_system.h
    gvk_types.h
    gvk_vertex.h
    memory_ranges.h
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
    vk_transient.cpp
    vk_context_state.cpp
    vk_context_ops.cpp
    vk_stream.h
    vk_stream.cpp
    vk_front.cpp
    vk_swapchain.cpp
    vk_native.cpp
    vk_diagnostics.cpp
    vk_raytracing.cpp
    vk_system.cpp
    gvk_loading.h
    gvk_loading.cpp
    device_account.h
    present_pacing.h
    submit_fifo.h
)

target_include_directories(xrVulkanCore
    PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/Externals/Vulkan-Headers/include"
    "${CMAKE_SOURCE_DIR}/Externals"
)

# The loading screen's presenter is the engine's DaLoadingBackend, the pipelines' files are written by the engine's file
# writer and the pipelines themselves made by its jobs, the recording thread is one of the engine's: these see the
# engine's headers.
set_source_files_properties(gvk_loading.cpp vk_pipeline.cpp vk_prewarm.cpp vk_stream.cpp PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/src;${CMAKE_SOURCE_DIR}/Externals")

target_compile_features(xrVulkanCore PUBLIC cxx_std_23)

target_link_libraries(xrVulkanCore
    PUBLIC
    xrVulkanShader
    setupapi
)

set_target_properties(xrVulkanCore PROPERTIES
    # Anonymous-namespace helpers of the separate files must not meet in one unity source.
    UNITY_BUILD OFF
    FOLDER "Layers"
)
