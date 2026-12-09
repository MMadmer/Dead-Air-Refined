// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The engine side of the shader front of the Vulkan renderer (docs/dead-air/vulkan-native/SHADERS.md): the setup
// after device creation, the engine-shader and native-shader compiles through xrVulkanShader with their caches, and
// the statistics line. Every object here is a container v2: SPIR-V with its reflection.
#pragma once

namespace xray::render::RENDER_NAMESPACE
{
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
// "[dxc] shaders: ..." at the end of level_Load and at shutdown.
void da_dxc_log_stats();

struct DaDxcDefine
{
    pcstr name;
    pcstr value; // null = "1"
};

enum DaDxcNativeFlags : u32
{
    DaDxcNative16BitTypes = 1u << 0, // -enable-16bit-types; ignored where the device has no native fp16
};

struct DaDxcNative
{
    pcstr path{};   // file under the shader root, e.g. "rt/rt_ao.hlsl"; names `source` when that is set
    pcstr source{}; // embedded text instead of the file (includes still resolve through the file system)
    pcstr entry{};
    pcstr target{}; // "cs_6_5", "ms_6_5", ...
    const DaDxcDefine* defines{};
    u32 define_count{};
    u32 flags{}; // DaDxcNativeFlags
};

// A native pass shader: HLSL 2021, row-major matrices like every engine shader, DXC's own preprocessor
// with #include through the file system (relative to the including file first, then the shader
// root), always defined GRIZZLY_DXC, GRIZZLY_VULKAN, GRIZZLY_SM (of the target), GRIZZLY_WAVE_LANES (with wave
// ops), GRIZZLY_MIN16 (with 16-bit min precision) and SMAP_ARRAY. Cached under
// shaders_cache_grizzly/r6_v2/<tag>/native/<path>.<entry>.<target>/<defines hash>. Thread-safe.
// false without the compiler, for a target above da_dxc_native_model(), for a library (no entry) or on a compile
// error (logged with the first error). `bytecode` receives the container v2.
bool da_dxc_compile_native(const DaDxcNative& request, xr_vector<u8>& bytecode);
// Shorthand for a file.
bool da_dxc_compile_native(pcstr path, pcstr entry, pcstr target, const DaDxcDefine* defines, u32 define_count,
    xr_vector<u8>& bytecode);

// ---- engine path (r4_shaders.cpp) ----

// "r6_v2\<tag>\" under shaders_cache_grizzly ("-plain" appended under -dxc_plain), "" without the compiler.
pcstr da_dxc_cache_dir();
// "r6_spirv\<tag>\" of the release's pack (gamedata\shaders_cache_pack) for this device class, "" when the pack has
// none. The pack's tag is the one it was built with: its files are the release's own, each checked by its source CRC.
pcstr da_dxc_pack_dir();

// One engine shader through DXC: the source with the engine's includer and macros (plus the GRIZZLY_* macros),
// DXC's own preprocessor, the engine's arguments. `target` is the engine's ("vs_5_0", "ms_6_5"): the stage letters
// are kept, the model becomes the session's. Mesh and amplification shaders compile at HLSL 2021, everything else at
// 2018. `object` receives the container v2; on failure `error` holds the first error line.
bool da_dxc_compile_engine(pcstr name, const void* source, size_t size, const gvk::ShaderMacro* macros, pcstr entry,
    pcstr target, xr_vector<u8>& object, xr_string& error);

// Cache file of an engine shader: the container v2, validated by the source CRC and a CRC of the contents. A hit
// counts as "cached".
bool da_dxc_cache_load(pcstr file, u32 source_crc, xr_vector<u8>& object);
void da_dxc_cache_store(pcstr file, u32 source_crc, const xr_vector<u8>& object);

// A permutation DXC or the device refused this session (its cache file and source CRC) is not compiled again.
bool da_dxc_refused(pcstr file, u32 source_crc);
void da_dxc_note_refusal(pcstr file, u32 source_crc);
} // namespace xray::render::RENDER_NAMESPACE
