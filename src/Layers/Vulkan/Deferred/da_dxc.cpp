// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The shader front's engine glue (da_dxc.h, docs/dead-air/vulkan-native/SHADERS.md). The compiler, the reflection, the
// container and what names a permutation are xrVulkanShader's (Shader/); this file decides what the session compiles
// with, reads and writes the caches and counts.

#include "stdafx.h"

#include "da_dxc.h"
#include "da_native_caps.h"
#include "r2.h"

#include "Layers/Vulkan/Core/vk_api.h"
#include "gvk_shader_permutation.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>

namespace xray::render
{
namespace
{
namespace gs = gvk::shader;

// Under shaders_cache_grizzly; the folders of the earlier containers and keys are removed at start.
constexpr char k_cache_root[] = "r6_v3";
constexpr pcstr k_old_cache_roots[] = {"r6_spirv", "r6_v2"};
// Under gamedata: the release's compiled shaders (GrizzlyShaders).
constexpr char k_pack_root[] = "shaders_cache_pack" DELIMITER "r6" DELIMITER;
// Engine shaders never target more: 6.7+ brings nothing they use.
constexpr u32 k_engine_model_cap = 0x66;
constexpr u32 k_cache_magic = 0x324C5844; // "DXL2"

struct DaDxcSetup
{
    bool engine{};        // engine shaders compile this session
    u32 native_model{};   // min(device, DXC), 0 = no compiler
    gs::Session session;  // what every compile has in common
    gs::PackIndex pack;   // empty without one
};
DaDxcSetup g_dxc;

// A file of the renderer's shader folder, else of the shader root itself (one the renderers share).
bool da_dxc_read_source(const std::string& path, std::string& text)
{
    for (pcstr folder : {RImplementation.getShaderPath(), ""})
    {
        string_path name;
        strconcat(sizeof(name), name, folder, path.c_str());
        for (char& c : name)
        {
            if (c == '/')
                c = _DELIMITER;
        }
        if (IReader* reader = FS.r_open("$game_shaders$", name))
        {
            text.assign(static_cast<const char*>(reader->pointer()), reader->length());
            FS.r_close(reader);
            return true;
        }
    }
    return false;
}
gs::Sources g_sources{&da_dxc_read_source};

struct DaDxcStats
{
    std::atomic<u32> compiled{}, cached{}, packed{}, failed{};
    std::atomic<u32> native_compiled{}, native_cached{}, native_packed{}, native_failed{};
    std::atomic<u64> compile_us{}, native_us{};
};
DaDxcStats g_stats;

u64 da_dxc_now_us()
{
    using namespace std::chrono;
    return u64(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
}

// "D:\game\dir\file.ps:85:1: error: ..." -> "file.ps:85:1: error: ...": DXC names an included file by its full path.
xr_string da_dxc_short_position(const std::string& line)
{
    for (size_t colon = line.find(':', 2); colon != std::string::npos; colon = line.find(':', colon + 1))
    {
        if (colon + 1 < line.size() && isdigit(u8(line[colon + 1])))
        {
            const size_t slash = line.find_last_of("\\/", colon);
            return (slash == std::string::npos ? line : line.substr(slash + 1)).c_str();
        }
    }
    return line.c_str();
}

// The first line that reports an error, else the first line.
xr_string da_dxc_first_error(const std::string& messages)
{
    xr_string first;
    size_t begin = 0;
    while (begin < messages.size())
    {
        size_t end = messages.find('\n', begin);
        if (end == std::string::npos)
            end = messages.size();
        const std::string line = messages.substr(begin, end - begin);
        if (first.empty() && !line.empty())
            first = da_dxc_short_position(line);
        if (line.find("error") != std::string::npos)
            return da_dxc_short_position(line);
        begin = end + 1;
    }
    return first.empty() ? xr_string("compilation failed") : first;
}

// Shaders DXC or the device refused this session, and those the release's pack knows not to compile: they are not
// compiled again and report no second error line.
std::mutex g_refusals_lock;
xr_vector<u64> g_refusals;

// "cs_6_5" -> 0x65; 0 when the target names no shader model 6.
u32 da_dxc_target_model(pcstr target)
{
    pcstr us = target ? strchr(target, '_') : nullptr;
    if (!us || us[1] != '6' || us[2] != '_' || us[3] < '0' || us[3] > '9')
        return 0;
    return 0x60 + u32(us[3] - '0');
}

// ---- the caches ----

void da_dxc_cache_path(string_path& out, const gs::Permutation& permutation, const gs::PermutationKey& key)
{
    string_path file;
    strconcat(sizeof(file), file, "shaders_cache_grizzly" DELIMITER, k_cache_root, DELIMITER,
        da_dxc_name(permutation, key).c_str());
    FS.update_path(out, "$app_data_root$", file);
}

// The player's cache: u32 'DXL2', u32 0, u64 the digest of the sources, the container.
bool da_dxc_cache_read(const gs::Permutation& permutation, const gs::PermutationKey& key, xr_vector<u8>& object)
{
    string_path file;
    da_dxc_cache_path(file, permutation, key);
    IReader* reader = FS.exist(file) ? FS.r_open(file) : nullptr;
    if (!reader)
        return false;
    bool ok = false;
    if (reader->length() > 16 && reader->r_u32() == k_cache_magic && reader->r_u32() == 0 && reader->r_u64() == key.source)
    {
        const u8* data = static_cast<const u8*>(reader->pointer());
        const size_t size = size_t(reader->elapsed());
        gs::ContainerView view;
        std::string error;
        if (gs::ReadContainer(data, size, view, error))
        {
            object.assign(data, data + size);
            ok = true;
        }
    }
    FS.r_close(reader);
    return ok;
}

// The release's pack; da_dxc_refused() has answered for what it knows not to compile. A module whose bytes are not the ones
// the index names is not taken.
bool da_dxc_pack_read(const gs::PermutationKey& key, xr_vector<u8>& object)
{
    const gs::PackEntry* entry = g_dxc.pack.find(key.whole());
    if (!entry)
        return false;
    string_path relative, file;
    strconcat(sizeof(relative), relative, k_pack_root, gs::PackModule(entry->module).c_str());
    for (char& c : relative)
    {
        if (c == '/')
            c = _DELIMITER;
    }
    FS.update_path(file, "$game_data$", relative);
    IReader* reader = FS.exist(file) ? FS.r_open(file) : nullptr;
    if (!reader)
        return false;
    const u8* data = static_cast<const u8*>(reader->pointer());
    const size_t size = size_t(reader->length());
    const bool ok = gs::Digest(data, size) == entry->module && gs::IsContainer(data, size);
    if (ok)
        object.assign(data, data + size);
    FS.r_close(reader);
    return ok;
}

void da_dxc_open_pack()
{
    if (strstr(Core.Params, "-no_shader_pack"))
        return;
    string_path relative, file;
    strconcat(sizeof(relative), relative, k_pack_root, "shaders.index");
    FS.update_path(file, "$game_data$", relative);
    IReader* reader = FS.exist(file) ? FS.r_open(file) : nullptr;
    if (!reader)
        return;
    std::string error;
    if (!g_dxc.pack.read(reader->pointer(), size_t(reader->length()), error))
        Msg("! [dxc] the release's compiled shaders are not read: %s", error.c_str());
    FS.r_close(reader);
}

void da_dxc_remove_old_caches()
{
    for (pcstr root : k_old_cache_roots)
    {
        string_path folder;
        FS.update_path(folder, "$app_data_root$", "shaders_cache_grizzly" DELIMITER);
        xr_strcat(folder, root);
        std::error_code ec;
        const std::filesystem::path path(folder);
        if (!std::filesystem::is_directory(path, ec))
            continue;
        const std::uintmax_t removed = std::filesystem::remove_all(path, ec);
        if (ec)
            Msg("! [dxc] the old shader cache %s was not removed: %s", folder, ec.message().c_str());
        else
            Msg("* [dxc] the old shader cache %s was removed (%u entries)", folder, u32(removed));
    }
}

// ---- the compile ----

bool da_dxc_compile(const gs::Permutation& permutation, xr_vector<u8>& object, xr_string& error)
{
    object.clear();
    std::vector<uint8_t> container;
    std::string messages;
    if (!gs::CompilePermutation(g_dxc.session, g_sources, permutation, container, messages))
    {
        error = da_dxc_first_error(messages);
        return false;
    }
    if (!messages.empty() && strstr(Core.Params, "-log_shader_warnings"))
        Msg("! [dxc] %s warnings:\n%s", permutation.path.c_str(), messages.c_str());
    object.assign(container.begin(), container.end());
    return true;
}

void da_dxc_selftest()
{
    // Exercises the include handler (the shader root after the includer's folder), the macros, a
    // wave intrinsic where the device has them, the cache and the reflection of a native pass.
    static constexpr char text[] = "#include \"common_defines.h\"\n"
                                   "RWByteAddressBuffer result : register(u0);\n"
                                   "[numthreads(64, 1, 1)]\n"
                                   "void main(uint3 id : SV_DispatchThreadID)\n"
                                   "{\n"
                                   "    float luminance = dot(float3(id), LUMINANCE_VECTOR);\n"
                                   "#if defined(GRIZZLY_WAVE_LANES)\n"
                                   "    luminance = WaveActiveSum(luminance);\n"
                                   "#endif\n"
                                   "    if (id.x == 0)\n"
                                   "        result.Store(0, asuint(luminance));\n"
                                   "}\n";
    DaDxcNative request;
    request.path = "native/dxc_selftest.hlsl";
    request.source = text;
    request.entry = "main";
    request.target = "cs_6_0";
    const u32 compiled = g_stats.native_compiled;
    const u64 start = da_dxc_now_us();
    xr_vector<u8> object;
    if (!da_dxc_compile_native(request, object))
    {
        Msg("! [dxc] native self-test failed: %s %s", request.path, request.target);
        return;
    }
    const float ms = float(da_dxc_now_us() - start) / 1000.f;
    gs::ContainerView view;
    std::string error;
    const bool read = gs::ReadContainer(object.data(), object.size(), view, error);
    const u32 bindings = read ? u32(view.reflection.resources.size()) : 0;
    if (!read || view.stage != gs::Stage::Compute || bindings != 1 ||
        view.reflection.resources[0].binding != gs::kBindingUav)
    {
        Msg("! [dxc] native self-test: %s %s gave %s with %u binding(s)", request.path, request.target,
            read ? "a container v2" : error.c_str(), bindings);
        return;
    }
    Msg("* [dxc] native self-test: %s %s %s, %u bytes of container v2, %u binding, %.1f ms", request.path,
        request.target, g_stats.native_compiled == compiled ? "from the cache" : "compiled", u32(object.size()), bindings,
        ms);
}
} // namespace

u32 da_dxc_compiler_model()
{
    static const u32 model = [] {
        std::string reason;
        if (!gs::LoadCompiler(nullptr, reason))
        {
            Msg("! [dxc] the shader compiler did not load: %s", reason.c_str());
            return 0u;
        }
        // "1.8.2505.1" -> 1.8: DXC 1.x targets shader model 6.x.
        u32 major = 0, minor = 0;
        if (sscanf_s(gs::CompilerVersion(), "%u.%u", &major, &minor) != 2 || major != 1)
            return 0u;
        return 0x60 + std::min(minor, 0xFu);
    }();
    return model;
}

void da_dxc_init(gvk::Device* device)
{
    g_dxc = DaDxcSetup{};
    const CHWNativeCaps& native = HW.native;
    const gvk::NativeCaps* caps = device ? gvk::GetNativeCaps(device) : nullptr;
    const u32 compiler_model = da_dxc_compiler_model();
    if (!compiler_model)
        Msg("! [dxc] no usable shader compiler - the Vulkan renderer cannot build shaders");
    if (compiler_model && caps)
        g_dxc.native_model = std::min(k_engine_model_cap, compiler_model);
    if (!g_dxc.native_model)
    {
        Msg("! [dxc] engine shaders do not compile: %s", caps ? "no shader model 6 compiler" : "not a Vulkan device");
        return;
    }

    gs::Session& session = g_dxc.session;
    session.model = g_dxc.native_model;
    session.waveLanes = native.waveOps ? native.waveLanesMin : 0;
#ifdef DEBUG
    session.flags = gs::CompileSkipOptimization | gs::CompileDebugInfo;
#endif
    // Source-level debugging in RenderDoc / Nsight.
    if (strstr(Core.Params, "-dxc_debug"))
        session.flags |= gs::CompileDebugInfo;
    if (strstr(Core.Params, "-shader_warnings_as_errors"))
        session.flags |= gs::CompileWarningsAsErrors;
    // The wave and quad paths of the engine shaders off: their A/B inside one binary, and the
    // way around a driver that mishandles them. Native passes keep the macro.
    session.plainEngine = strstr(Core.Params, "-dxc_plain") != nullptr;

    g_dxc.engine = true;
    g_sources.forget();
    da_dxc_remove_old_caches();
    da_dxc_open_pack();

    string32 waves = "no wave ops";
    if (session.waveLanes)
        xr_sprintf(waves, "waves %u-%u", native.waveLanesMin, native.waveLanesMax);
    Msg("* [dxc] dxcompiler %s, engine shaders SM %u.%u, %s", gs::CompilerVersion(), session.model >> 4,
        session.model & 0xF, waves);
    Msg("* [dxc] shader cache %s, %u permutations in the release's pack", k_cache_root, u32(g_dxc.pack.size()));
    if (session.plainEngine)
        Msg("* [dxc] -dxc_plain: engine shaders without the wave and quad paths");
    da_dxc_selftest();
}

bool da_dxc_active() { return g_dxc.engine; }

u32 da_dxc_shader_model() { return g_dxc.engine ? g_dxc.session.model : 0; }

u32 da_dxc_native_model() { return g_dxc.native_model; }

void da_dxc_forget_sources() { g_sources.forget(); }

const gs::Sources& da_dxc_sources() { return g_sources; }

void da_dxc_log_stats()
{
    string64 refused{}, native_errors{};
    if (const u32 failed = g_stats.failed)
        xr_sprintf(refused, ", %u refused", failed);
    if (const u32 failed = g_stats.native_failed)
        xr_sprintf(native_errors, ", %u failed", failed);
    Msg("* [dxc] shaders: %u compiled (%.1f s), %u cached, %u from the pack%s; native %u compiled (%.1f s), %u cached, "
        "%u from the pack%s",
        g_stats.compiled.load(), float(g_stats.compile_us) / 1e6f, g_stats.cached.load(), g_stats.packed.load(), refused,
        g_stats.native_compiled.load(), float(g_stats.native_us) / 1e6f, g_stats.native_cached.load(),
        g_stats.native_packed.load(), native_errors);
    // The files read for the keys: an edit made from now on is seen by the next shader made.
    g_sources.forget();
}

bool da_dxc_compile_native(const DaDxcNative& request, xr_vector<u8>& bytecode)
{
    bytecode.clear();
    if (!request.path || !request.target)
        return false;
    if (!g_dxc.native_model)
    {
        Msg("! [dxc] native %s: no DXC this session", request.path);
        return false;
    }
    // Libraries (DXR state objects) have no Vulkan form: the RT passes are compute shaders.
    if (!request.entry)
    {
        Msg("! [dxc] native %s: libraries are not compiled for Vulkan", request.path);
        ++g_stats.native_failed;
        return false;
    }
    const u32 model = da_dxc_target_model(request.target);
    if (!model || model > g_dxc.native_model)
    {
        Msg("! [dxc] native %s: target %s is above the session's SM %u.%u", request.path, request.target,
            g_dxc.native_model >> 4, g_dxc.native_model & 0xF);
        ++g_stats.native_failed;
        return false;
    }

    gs::Permutation permutation;
    permutation.native = true;
    permutation.path = gs::SourcePath(request.path);
    permutation.entry = request.entry;
    permutation.target = request.target;
    for (u32 i = 0; i < request.define_count; ++i)
    {
        const DaDxcDefine& define = request.defines[i];
        if (define.name)
            permutation.defines.push_back({define.name, define.value ? define.value : "1"});
    }
    std::string text;
    if (request.source)
        text = request.source;
    else if (!g_sources.read(permutation.path, text))
    {
        Msg("! [dxc] native %s: file not found", permutation.path.c_str());
        ++g_stats.native_failed;
        return false;
    }
    permutation.source = text;

    const gs::PermutationKey key = gs::KeyOf(g_dxc.session, g_sources, permutation);
    if (da_dxc_refused(permutation, key))
        return false;
    if (da_dxc_cache_read(permutation, key, bytecode))
    {
        ++g_stats.native_cached;
        return true;
    }
    if (da_dxc_pack_read(key, bytecode))
    {
        ++g_stats.native_packed;
        return true;
    }

    const u64 start = da_dxc_now_us();
    xr_string error;
    const bool ok = da_dxc_compile(permutation, bytecode, error);
    g_stats.native_us += da_dxc_now_us() - start;
    if (!ok)
    {
        ++g_stats.native_failed;
        da_dxc_note_refusal(key);
        Msg("! [dxc] native %s %s: %s", permutation.path.c_str(), request.target, error.c_str());
        return false;
    }
    ++g_stats.native_compiled;
    da_dxc_store(permutation, key, bytecode);
    return true;
}

xr_string da_dxc_name(const gs::Permutation& permutation, const gs::PermutationKey& key)
{
    string32 digest;
    xr_sprintf(digest, "%016llx", key.name);
    xr_string name = permutation.path.c_str();
    for (char& c : name)
    {
        if (c == '/')
            c = _DELIMITER;
    }
    return name + _DELIMITER + digest;
}

gs::PermutationKey da_dxc_key(const gs::Permutation& permutation) { return gs::KeyOf(g_dxc.session, g_sources, permutation); }

bool da_dxc_load(const gs::Permutation& permutation, const gs::PermutationKey& key, xr_vector<u8>& object)
{
    if (da_dxc_cache_read(permutation, key, object))
        ++g_stats.cached;
    else if (da_dxc_pack_read(key, object))
        ++g_stats.packed;
    else
        return false;
    return true;
}

void da_dxc_store(const gs::Permutation& permutation, const gs::PermutationKey& key, const xr_vector<u8>& object)
{
    string_path file;
    da_dxc_cache_path(file, permutation, key);
    CMemoryWriter writer;
    writer.w_u32(k_cache_magic);
    writer.w_u32(0);
    writer.w_u64(key.source);
    writer.w(object.data(), object.size());
    writer.save_to(file);
}

bool da_dxc_compile_engine(const gs::Permutation& permutation, xr_vector<u8>& object, xr_string& error)
{
    object.clear();
    if (!g_dxc.engine)
    {
        error = "DXC is off";
        return false;
    }
    const u64 start = da_dxc_now_us();
    const bool ok = da_dxc_compile(permutation, object, error);
    g_stats.compile_us += da_dxc_now_us() - start;
    ++(ok ? g_stats.compiled : g_stats.failed);
    return ok;
}

bool da_dxc_refused(const gs::Permutation& permutation, const gs::PermutationKey& key)
{
    const u64 whole = key.whole();
    std::lock_guard lock(g_refusals_lock);
    if (std::find(g_refusals.begin(), g_refusals.end(), whole) != g_refusals.end())
        return true;
    const gs::PackEntry* entry = g_dxc.pack.find(whole);
    if (!entry || entry->module)
        return false;
    g_refusals.push_back(whole);
    ++(permutation.native ? g_stats.native_failed : g_stats.failed);
    Msg("! [dxc] %s: the release's pack says that it does not compile, -no_shader_pack names the error",
        da_dxc_name(permutation, key).c_str());
    return true;
}

void da_dxc_note_refusal(const gs::PermutationKey& key)
{
    std::lock_guard lock(g_refusals_lock);
    if (std::find(g_refusals.begin(), g_refusals.end(), key.whole()) == g_refusals.end())
        g_refusals.push_back(key.whole());
}

bool da_dxc_compile_native(pcstr path, pcstr entry, pcstr target, const DaDxcDefine* defines, u32 define_count,
    xr_vector<u8>& bytecode)
{
    DaDxcNative request;
    request.path = path;
    request.entry = entry;
    request.target = target;
    request.defines = defines;
    request.define_count = define_count;
    return da_dxc_compile_native(request, bytecode);
}
} // namespace xray::render
