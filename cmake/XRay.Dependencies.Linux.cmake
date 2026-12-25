include_guard()

# A library of the system. What a package for development would add is a link and the headers, and the headers are here.
function(xray_add_system_library target name version includes)
    find_library(XRAY_LIBRARY_${name} NAMES ${name} lib${name}.so.${version} REQUIRED)
    add_library(${target} SHARED IMPORTED GLOBAL)
    set_target_properties(${target} PROPERTIES
        IMPORTED_LOCATION "${XRAY_LIBRARY_${name}}"
        INTERFACE_INCLUDE_DIRECTORIES "${includes}"
    )
endfunction()

xray_add_system_library(LZO::LZO lzo2 2 "${XRAY_SDK_INCLUDE_DIR}")
xray_add_system_library(Ogg::Ogg ogg 0 "${XRAY_SDK_INCLUDE_DIR}")
xray_add_system_library(Theora::Theora theora 0 "${XRAY_SDK_INCLUDE_DIR}")
xray_add_system_library(Vorbis::Vorbis vorbis 0 "${XRAY_SDK_INCLUDE_DIR}")
xray_add_system_library(Vorbis::VorbisFile vorbisfile 3 "${XRAY_SDK_INCLUDE_DIR}")
xray_add_system_library(OpenAL::OpenAL openal 1 "${CMAKE_SOURCE_DIR}/Externals/openal-soft/include")

# DLSS (Externals/dlss/README.md): what is linked finds NGX in NVIDIA's driver, and NGX finds the library of DLSS beside the
# program by this very name.
set(XRAY_DLSS_DIR "${CMAKE_SOURCE_DIR}/Externals/dlss")
set(XRAY_DLSS_RUNTIME_FILE "${XRAY_DLSS_DIR}/bin/linux-x64/libnvidia-ngx-dlss.so.310.9.16")
add_library(NVIDIA::NGX STATIC IMPORTED GLOBAL)
set_target_properties(NVIDIA::NGX PROPERTIES
    IMPORTED_LOCATION "${XRAY_DLSS_DIR}/lib/linux-x64/libnvsdk_ngx.a"
    INTERFACE_INCLUDE_DIRECTORIES "${XRAY_DLSS_DIR}/include"
    INTERFACE_LINK_LIBRARIES "${CMAKE_DL_LIBS}"
)

xray_join_licenses(
    "NVIDIA DLSS (libnvidia-ngx-dlss.so)|dlss/LICENSE.txt"
    "AMD FidelityFX SDK (inside xrEngine)|fidelityfx-sdk/license.md"
    "AMD FidelityFX SDK: third parties|fidelityfx-sdk/3rdpartynotice.md"
    "Microsoft DirectX Shader Compiler (libdxcompiler.so)|dxc/LICENSE-MS.txt"
    "DirectX Shader Compiler: LLVM|dxc/LICENSE-LLVM.txt"
    "DirectX Shader Compiler: MIT|dxc/LICENCE-MIT.txt"
    "Zstandard, decoder|zstd/LICENSE"
)

# What lies beside a program that compiles shaders.
function(xray_stage_shader_compiler target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/Externals/dxc/bin/linux-x64/libdxcompiler.so" "$<TARGET_FILE_DIR:${target}>"
        VERBATIM
    )
endfunction()

function(xray_stage_runtime target)
    xray_stage_shader_compiler(${target})
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${XRAY_DLSS_RUNTIME_FILE}" "${XRAY_THIRD_PARTY_LICENSES}" "$<TARGET_FILE_DIR:${target}>"
        VERBATIM
    )
endfunction()
