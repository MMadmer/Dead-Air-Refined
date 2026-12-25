# The FSR SDK for Linux: AMD ships libraries for Windows alone, and here is the same interface (ffx-api) out of its
# sources - the FSR 3.1 upscaler, the frame generation with its swap chain, the Vulkan backend (README.md).
set(FFX_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/source")
set(FFX_PORT "${CMAKE_CURRENT_SOURCE_DIR}/port")
set(FFX_BLOBS "${CMAKE_CURRENT_BINARY_DIR}/shaders")
set(FFX_DXC "${CMAKE_SOURCE_DIR}/Externals/dxc")

# The shaders become headers at build time, by the compiler the engine's own shaders are compiled with.
add_executable(ffx_shader_blobs EXCLUDE_FROM_ALL "${FFX_PORT}/shader_blobs.cpp")
target_compile_features(ffx_shader_blobs PRIVATE cxx_std_23)
target_include_directories(ffx_shader_blobs SYSTEM PRIVATE "${FFX_DXC}/include/dxc")
target_link_libraries(ffx_shader_blobs PRIVATE "${FFX_DXC}/bin/linux-x64/libdxcompiler.so" ZLIB::ZLIBSTATIC)
set_target_properties(ffx_shader_blobs PROPERTIES FOLDER "Externals" UNITY_BUILD OFF)

set(FFX_BLOB_HEADERS)

# ffx_add_shaders(<directory of the shaders> <directory of their headers> OPTIONS ... DEFINITIONS ... SHADERS ...)
# The options and definitions are those of AMD's own build (SDK 1.1.4, CMakeCompile*Shaders.txt).
function(ffx_add_shaders directory includes)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "OPTIONS;DEFINITIONS;SHADERS")
    list(TRANSFORM arg_OPTIONS PREPEND "-P")
    list(TRANSFORM arg_DEFINITIONS PREPEND "-D")
    file(GLOB_RECURSE headers CONFIGURE_DEPENDS "${includes}/*.h" "${FFX_SOURCE}/api/internal/gpu/*.h")
    foreach (shader IN LISTS arg_SHADERS)
        set(outputs)
        foreach (variant "" _wave64 _16bit _wave64_16bit)
            list(APPEND outputs "${FFX_BLOBS}/${shader}${variant}_permutations.h")
        endforeach()
        add_custom_command(OUTPUT ${outputs}
            COMMAND ${CMAKE_COMMAND} -E make_directory "${FFX_BLOBS}"
            COMMAND ffx_shader_blobs "${directory}/${shader}.hlsl" "${FFX_BLOBS}" "-I${includes}"
                -DFFX_GPU=1 -DFFX_HLSL=1 ${arg_DEFINITIONS} ${arg_OPTIONS}
            DEPENDS ffx_shader_blobs "${directory}/${shader}.hlsl" ${headers} "${FFX_DXC}/bin/linux-x64/libdxcompiler.so"
            COMMENT "FSR: ${shader}"
            VERBATIM
        )
        list(APPEND FFX_BLOB_HEADERS ${outputs})
    endforeach()
    set(FFX_BLOB_HEADERS "${FFX_BLOB_HEADERS}" PARENT_SCOPE)
endfunction()

ffx_add_shaders("${FFX_SOURCE}/upscalers/fsr3/internal/shaders" "${FFX_SOURCE}/upscalers/fsr3/include/gpu"
    OPTIONS
        FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE
        FFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT
        FFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS
        FFX_FSR3UPSCALER_OPTION_JITTERED_MOTION_VECTORS
        FFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH
        FFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING
    DEFINITIONS
        FFX_FSR3UPSCALER_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF=0
        FFX_FSR3UPSCALER_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF=0
        FFX_FSR3UPSCALER_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF=1
        FFX_FSR3UPSCALER_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF=0
        FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE=2
    SHADERS
        ffx_fsr3upscaler_accumulate_pass
        ffx_fsr3upscaler_autogen_reactive_pass
        ffx_fsr3upscaler_debug_view_pass
        ffx_fsr3upscaler_luma_instability_pass
        ffx_fsr3upscaler_luma_pyramid_pass
        ffx_fsr3upscaler_prepare_inputs_pass
        ffx_fsr3upscaler_prepare_reactivity_pass
        ffx_fsr3upscaler_rcas_pass
        ffx_fsr3upscaler_shading_change_pass
        ffx_fsr3upscaler_shading_change_pyramid_pass
)

ffx_add_shaders("${FFX_SOURCE}/framegeneration/fsr3/internal/shaders" "${FFX_SOURCE}/framegeneration/fsr3/include/gpu"
    OPTIONS
        FFX_FRAMEINTERPOLATION_OPTION_LOW_RES_MOTION_VECTORS
        FFX_FRAMEINTERPOLATION_OPTION_JITTER_MOTION_VECTORS
        FFX_FRAMEINTERPOLATION_OPTION_INVERTED_DEPTH
    DEFINITIONS
        FFX_FRAMEINTERPOLATION_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF=0
        FFX_FRAMEINTERPOLATION_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF=0
        FFX_FRAMEINTERPOLATION_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF=1
        FFX_FRAMEINTERPOLATION_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF=0
        FFX_FRAMEINTERPOLATION_OPTION_UPSAMPLE_USE_LANCZOS_TYPE=2
    SHADERS
        ffx_frameinterpolation_compute_game_vector_field_inpainting_pyramid_pass
        ffx_frameinterpolation_compute_inpainting_pyramid_pass
        ffx_frameinterpolation_debug_view_pass
        ffx_frameinterpolation_disocclusion_mask_pass
        ffx_frameinterpolation_game_motion_vector_field_pass
        ffx_frameinterpolation_inpainting_pass
        ffx_frameinterpolation_optical_flow_vector_field_pass
        ffx_frameinterpolation_pass
        ffx_frameinterpolation_reconstruct_and_dilate_pass
        ffx_frameinterpolation_reconstruct_previous_depth_pass
        ffx_frameinterpolation_setup_pass
)

ffx_add_shaders("${FFX_SOURCE}/framegeneration/fsr3/internal/shaders" "${FFX_SOURCE}/framegeneration/fsr3/include/gpu"
    OPTIONS
        FFX_OPTICALFLOW_OPTION_HDR_COLOR_INPUT
    SHADERS
        ffx_opticalflow_compute_luminance_pyramid_pass
        ffx_opticalflow_compute_optical_flow_advanced_pass_v5
        ffx_opticalflow_compute_scd_divergence_pass
        ffx_opticalflow_filter_optical_flow_pass_v5
        ffx_opticalflow_generate_scd_histogram_pass
        ffx_opticalflow_prepare_luma_pass
        ffx_opticalflow_scale_optical_flow_advanced_pass_v5
)

add_library(ffx_vulkan STATIC EXCLUDE_FROM_ALL
    ${FFX_BLOB_HEADERS}
    "${FFX_PORT}/providers.cpp"
    "${FFX_PORT}/vulkan_calls.cpp"
    "${FFX_PORT}/win32.cpp"
    "${FFX_SOURCE}/api/internal/ffx_api.cpp"
    "${FFX_SOURCE}/api/internal/ffx_assert.cpp"
    "${FFX_SOURCE}/api/internal/ffx_message.cpp"
    "${FFX_SOURCE}/api/internal/ffx_object_management.cpp"
    "${FFX_SOURCE}/api/internal/ffx_query_fallback.cpp"
    "${FFX_SOURCE}/backend/vk/ffx_backends_vk.cpp"
    "${FFX_SOURCE}/backend/vk/ffx_vk.cpp"
    "${FFX_SOURCE}/framegeneration/fsr3/internal/ffx_frameinterpolation.cpp"
    "${FFX_SOURCE}/framegeneration/fsr3/internal/ffx_frameinterpolation_shaderblobs.cpp"
    "${FFX_SOURCE}/framegeneration/fsr3/internal/ffx_opticalflow.cpp"
    "${FFX_SOURCE}/framegeneration/fsr3/internal/ffx_opticalflow_shaderblobs.cpp"
    "${FFX_SOURCE}/framegeneration/fsr3/internal/ffx_provider_fsr3framegeneration.cpp"
    "${FFX_SOURCE}/framegeneration/fsr3/vk/FrameInterpolationSwapchainVK.cpp"
    "${FFX_SOURCE}/framegeneration/fsr3/vk/FrameInterpolationSwapchainVK_DebugPacing.cpp"
    "${FFX_SOURCE}/framegeneration/fsr3/vk/FrameInterpolationSwapchainVK_Helpers.cpp"
    "${FFX_SOURCE}/framegeneration/fsr3/vk/FrameInterpolationSwapchainVK_UiComposition.cpp"
    "${FFX_SOURCE}/framegeneration/fsr3/vk/ffx_provider_framegenerationswapchain_vk.cpp"
    "${FFX_SOURCE}/upscalers/fsr3/internal/ffx_fsr3upscaler.cpp"
    "${FFX_SOURCE}/upscalers/fsr3/internal/ffx_fsr3upscaler_shaderblobs.cpp"
    "${FFX_SOURCE}/upscalers/fsr3/internal/ffx_provider_fsr3upscale.cpp"
)
add_library(AMD::FidelityFXAPI ALIAS ffx_vulkan)

target_compile_features(ffx_vulkan PRIVATE cxx_std_20)
target_compile_definitions(ffx_vulkan PRIVATE FFX_BACKEND_VK FFX_UPSCALER FFX_FRAMEGENERATION VK_NO_PROTOTYPES)
# Microsoft's extensions are the literals of ffx_provider_fsr3upscale.cpp; __declspec stands in the headers too.
target_compile_options(ffx_vulkan
    PRIVATE
        -fms-extensions
        "SHELL:-include \"${FFX_PORT}/crt.h\""
        "SHELL:-include \"${FFX_PORT}/vulkan_calls.h\""
        -w
    INTERFACE -fdeclspec
)
# (The SDK passes its messages on for Windows and the Xbox alone.)
set_source_files_properties("${FFX_SOURCE}/api/internal/ffx_message.cpp" PROPERTIES
    COMPILE_DEFINITIONS _GAMING_XBOX
    COMPILE_OPTIONS "-include;${FFX_PORT}/Windows.h"
)
target_include_directories(ffx_vulkan
    PRIVATE
        "${FFX_PORT}"
        "${FFX_BLOBS}"
)
target_include_directories(ffx_vulkan SYSTEM PUBLIC "${CMAKE_SOURCE_DIR}/Externals/Vulkan-Headers/include")
target_include_directories(ffx_vulkan SYSTEM INTERFACE
    "${FFX_PORT}/include"
    "${FFX_SOURCE}/api/include"
    "${FFX_SOURCE}/framegeneration/include"
    "${FFX_SOURCE}/upscalers/include"
)
target_link_libraries(ffx_vulkan PRIVATE ZLIB::ZLIBSTATIC)
set_target_properties(ffx_vulkan PROPERTIES FOLDER "Externals" UNITY_BUILD OFF)
