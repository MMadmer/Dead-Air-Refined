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
endfunction()
