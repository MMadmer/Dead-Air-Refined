# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# pack_convert: converts the shader pack of the Vulkan renderer to container v2 and proves the reflection
# (docs/dead-air/vulkan-native/SHADERS.md section 6). Stand-alone; not part of the parent build.
#   cmake -S tools/vulkan_native/pack_convert -B <scratch> -G "Visual Studio 18 2026" -A x64
#   cmake --build <scratch> --config Release
cmake_minimum_required(VERSION 3.20)
project(pack_convert CXX)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
add_subdirectory("${REPO_ROOT}/src/Layers/Vulkan/Shader" xrVulkanShader)

add_executable(pack_convert
    pack_convert.h
    main.cpp
    legacy.cpp
    twin.cpp
    compare.cpp
    prove.cpp
)
target_compile_features(pack_convert PRIVATE cxx_std_20)
target_compile_definitions(pack_convert PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(pack_convert PRIVATE /W4 /utf-8)
target_link_libraries(pack_convert PRIVATE xrVulkanShader)

# The tool loads the compiler the game ships.
add_custom_command(TARGET pack_convert POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${REPO_ROOT}/Externals/dxc/bin/x64/dxcompiler.dll"
        "$<TARGET_FILE_DIR:pack_convert>"
)
