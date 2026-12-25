// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The engine side of the shader front of the Vulkan renderer (docs/dead-air/vulkan-native/SHADERS.md): the setup
// after device creation, the engine-shader and native-shader compiles through xrVulkanShader with their caches, and
// the statistics line. Every object here is a container v2: SPIR-V with its reflection.
#pragma once

#include "Layers/Vulkan/Shader/gvk_shader_permutation.h"

namespace xray::render
{
// The folder of the renderer's shaders within $game_shaders$.
inline constexpr pcstr da_dxc_shader_folder = "r3\\";
// After the device exists (CHW::CreateDevice): shader model choice, "[dxc]" setup line, native self-test.
void da_dxc_init(gvk::Device* device);
// Engine shaders compile this session (the compiler is loaded and the device is Vulkan).
bool da_dxc_active();
// Shader model of the engine shaders (0x60..0x66), 0 without the compiler.
u32 da_dxc_shader_model();
// Highest shader model a native pass may target (min(device, DXC)), 0 without the compiler.
u32 da_dxc_native_model();
// The highest shader model the loaded DXC targets (0 when dxcompiler.dll does not load); loads it on first use.
u32 da_dxc_compiler_model();
// "[dxc] shaders: ..." at the end of a level's load and at shutdown.
void da_dxc_log_stats();
// The shader files may have changed on the disk: the next keys are made of what lies there.
void da_dxc_forget_sources();
// The shader folder as the compiler reads it.
const gvk::shader::Sources& da_dxc_sources();

struct DaDxcDefine
{
    pcstr name;
    pcstr value; // null = "1"
};

struct DaDxcNative
{
    pcstr path{};   // file under the shader root, e.g. "rt/rt_ao.hlsl"; names `source` when that is set
    pcstr source{}; // embedded text instead of the file (includes still resolve through the file system)
    pcstr entry{};
    pcstr target{}; // "cs_6_5", "vs_6_6", ...
    const DaDxcDefine* defines{};
    u32 define_count{};
};

// A native pass shader: HLSL 2021, row-major matrices like every engine shader, DXC's own preprocessor
// with #include through the file system (relative to the including file first, then the shader
// root), always defined GRIZZLY_DXC, GRIZZLY_VULKAN, GRIZZLY_SM (of the target), GRIZZLY_WAVE_LANES (with wave
// ops) and SMAP_ARRAY. Taken from the player's cache or the release's pack when one has it: what a new pass is compiled
// with goes into gvk_shader_options.inl (GVK_NATIVE) to be packed. Thread-safe.
// false without the compiler, for a target above da_dxc_native_model(), for a library (no entry) or on a compile
// error (logged with the first error). `bytecode` receives the container v2.
bool da_dxc_compile_native(const DaDxcNative& request, xr_vector<u8>& bytecode);
// Shorthand for a file.
bool da_dxc_compile_native(pcstr path, pcstr entry, pcstr target, const DaDxcDefine* defines, u32 define_count,
    xr_vector<u8>& bytecode);

// ---- engine path (r4_shaders.cpp) ----

// What the caches know a permutation by. Its path is a gvk::shader::SourcePath.
gvk::shader::PermutationKey da_dxc_key(const gvk::shader::Permutation& permutation);
// "combine_1.ps\0123456789abcdef": the name in the player's cache, the log and the layer's reports.
xr_string da_dxc_name(const gvk::shader::Permutation& permutation, const gvk::shader::PermutationKey& key);
// The container from the player's cache (shaders_cache_grizzly\r6_v3), else from the release's pack
// (gamedata\shaders_cache_pack\r6, none with -no_shader_pack).
bool da_dxc_load(const gvk::shader::Permutation& permutation, const gvk::shader::PermutationKey& key, xr_vector<u8>& object);
void da_dxc_store(const gvk::shader::Permutation& permutation, const gvk::shader::PermutationKey& key,
    const xr_vector<u8>& object);
// `object` receives the container v2; on failure `error` holds the first error line.
bool da_dxc_compile_engine(const gvk::shader::Permutation& permutation, xr_vector<u8>& object, xr_string& error);

// A permutation DXC or the device refused this session, or the release's pack knows not to compile, is not compiled.
bool da_dxc_refused(const gvk::shader::Permutation& permutation, const gvk::shader::PermutationKey& key);
void da_dxc_note_refusal(const gvk::shader::PermutationKey& key);
} // namespace xray::render
