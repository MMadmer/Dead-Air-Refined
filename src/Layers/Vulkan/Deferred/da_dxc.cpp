// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The shader front's engine glue (da_dxc.h, docs/dead-air/vulkan-native/SHADERS.md). The compiler, the reflection
// and the container are xrVulkanShader's (Shader/); this file decides what the session compiles with, builds the
// argument lists, caches and counts.

#include "stdafx.h"

#include "da_dxc.h"
#include "Layers/Vulkan/Render/gvk_switch.h"
#include "da_native_caps.h"
#include "r2.h"

#include "Layers/Vulkan/Core/vk_api.h"
#include "gvk_shader.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <mutex>

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
namespace gs = gvk::shader;

// The caches of container v2. The first container's cache (r6_spirv) is removed at start; the release's pack keeps
// that name, its files converted to container v2 (tools/vulkan_native/pack_convert).
constexpr char k_cache_root[] = "r6_v2";
constexpr char k_old_cache_root[] = "r6_spirv";
constexpr char k_pack_root[] = "r6_spirv";
// Engine shaders never target more: 6.7+ brings nothing they use, and every model is a cache
// directory and an audit run.
constexpr u32 k_engine_model_cap = 0x66;
constexpr u32 k_cache_magic = 0x314C5844; // "DXL1"

// The engine's arguments beside the library's own (gvk::shader::CompileArguments, which carries -Zpr). "-I ." makes
// the shader root the fallback after the including file's folder.
constexpr const wchar_t* k_engine_args[] = {
    L"-Wno-conversion", L"-Wno-for-redefinition", L"-Wno-effects-syntax", L"-I", L"."};
constexpr const wchar_t* k_native_args[] = {L"-I", L"."};

struct DaDxcSetup
{
    bool engine{};         // engine shaders compile this session
    u32 engine_model{};    // 0x60..0x66
    u32 native_model{};    // min(device, DXC), 0 = no compiler
    u32 wave_lanes{};      // GRIZZLY_WAVE_LANES, 0 without wave ops
    bool min16{};          // GRIZZLY_MIN16
    bool plain{};          // -dxc_plain: engine shaders without GRIZZLY_WAVE_LANES / GRIZZLY_MIN16
    bool fp16{};           // native 16-bit types
    u32 flags{};           // gvk::shader::CompileFlags of every compile
    string32 tag{};        // sm66-w32-m16-<crc>
    string64 cache_dir{};  // "r6_v2\<tag>[-plain]\"
    string64 pack_dir{};   // "r6_spirv\<the pack's tag>\", "" without one
    string16 engine_sm{};  // GRIZZLY_SM of engine shaders ("66")
    string16 wave{};       // GRIZZLY_WAVE_LANES value
};
DaDxcSetup g_dxc;

struct DaDxcStats
{
    std::atomic<u32> compiled{}, cached{}, failed{};
    std::atomic<u32> native_compiled{}, native_cached{}, native_failed{};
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

// Shaders DXC or the device refused this session, by cache file and source CRC: they are not compiled again and
// report no second error line.
std::mutex g_refusals_lock;
xr_vector<u64> g_refusals;

u64 da_dxc_refusal_key(pcstr file, u32 source_crc) { return (u64(crc32(file, u32(xr_strlen(file)))) << 32) | source_crc; }

// "cs_6_5" -> 0x65; 0 when the target names no shader model 6.
u32 da_dxc_target_model(pcstr target)
{
    pcstr us = target ? strchr(target, '_') : nullptr;
    if (!us || us[1] != '6' || us[2] != '_' || us[3] < '0' || us[3] > '9')
        return 0;
    return 0x60 + u32(us[3] - '0');
}

// ---- files under the shader root ----

// Forward slashes, no "./" parts, "a/../" collapsed.
xr_string da_dxc_normalize(pcstr path)
{
    xr_vector<xr_string> parts;
    xr_string part;
    for (pcstr p = path;; ++p)
    {
        if (*p == '/' || *p == '\\' || !*p)
        {
            if (part == "..")
            {
                if (!parts.empty())
                    parts.pop_back();
            }
            else if (!part.empty() && part != ".")
                parts.push_back(part);
            part.clear();
            if (!*p)
                break;
        }
        else
            part += *p;
    }
    xr_string out;
    for (const xr_string& p : parts)
    {
        if (!out.empty())
            out += '/';
        out += p;
    }
    return out;
}

IReader* da_dxc_open(const xr_string& path, bool shader_path = true)
{
    string_path name;
    strconcat(sizeof(name), name, shader_path ? RImplementation.getShaderPath() : "", path.c_str());
    for (char& c : name)
    {
        if (c == '/')
            c = '\\';
    }
    return FS.r_open("$game_shaders$", name);
}

xr_string da_dxc_folder(const xr_string& path)
{
    const size_t slash = path.rfind('/');
    return slash == xr_string::npos ? xr_string() : path.substr(0, slash + 1);
}

// The quoted or angled name of an #include line, empty for any other line.
xr_string da_dxc_include_name(pcstr line, pcstr end)
{
    while (line < end && (*line == ' ' || *line == '\t'))
        ++line;
    if (line >= end || *line != '#')
        return {};
    ++line;
    while (line < end && (*line == ' ' || *line == '\t'))
        ++line;
    if (end - line < 7 || strncmp(line, "include", 7) != 0)
        return {};
    line += 7;
    while (line < end && (*line == ' ' || *line == '\t'))
        ++line;
    if (line >= end || (*line != '"' && *line != '<'))
        return {};
    const char close = *line == '"' ? '"' : '>';
    pcstr name = ++line;
    while (line < end && *line != close)
        ++line;
    return line < end ? xr_string(name, line) : xr_string();
}

// crc32 of a native source and every file it includes, resolved like the compile does: the
// including file's folder first, then the shader root. Missing files are left to DXC to report.
void da_dxc_native_crc(const xr_string& path, pcstr text, size_t size, u32& crc, xr_vector<xr_string>& visited)
{
    if (visited.size() > 256 || std::find(visited.begin(), visited.end(), path) != visited.end())
        return;
    visited.push_back(path);
    crc = crc32(text, u32(size), crc);
    const xr_string folder = da_dxc_folder(path);
    for (pcstr line = text, end = text + size; line < end;)
    {
        pcstr eol = line;
        while (eol < end && *eol != '\n')
            ++eol;
        const xr_string include = da_dxc_include_name(line, eol);
        line = eol + 1;
        if (include.empty())
            continue;
        for (const xr_string& candidate : {da_dxc_normalize((folder + include).c_str()), da_dxc_normalize(include.c_str())})
        {
            if (IReader* file = da_dxc_open(candidate))
            {
                da_dxc_native_crc(candidate, static_cast<pcstr>(file->pointer()), file->length(), crc, visited);
                FS.r_close(file);
                break;
            }
        }
    }
}

bool da_dxc_native_include(void* /*user*/, const char* file, std::string& text)
{
    const xr_string path = da_dxc_normalize(file);
    IReader* reader = path.empty() ? nullptr : da_dxc_open(path);
    if (!reader)
        return false;
    text.assign(static_cast<const char*>(reader->pointer()), reader->length());
    FS.r_close(reader);
    return true;
}

// The engine's includer: a name under the renderer's shader folder, else under the shader root itself (a shared
// file). DXC offers the path relative to the including file first, then the root ("-I ."): the files the cache key
// hashes (getFileCrc32 walks every include from its includer's folder).
bool da_dxc_engine_include(void* /*user*/, const char* file, std::string& text)
{
    const xr_string path = da_dxc_normalize(file);
    if (path.empty())
        return false;
    IReader* reader = da_dxc_open(path);
    if (!reader)
        reader = da_dxc_open(path, false);
    if (!reader)
        return false;
    text.assign(static_cast<const char*>(reader->pointer()), reader->length());
    FS.r_close(reader);
    return true;
}

// ---- the compile ----

// One compile through xrVulkanShader to container v2: SPIR-V and the reflection read from it.
bool da_dxc_compile(const gs::CompileRequest& request, xr_vector<u8>& object, std::string& messages)
{
    object.clear();
    gs::CompileResult result;
    if (!gs::Compile(request, result))
    {
        messages = std::move(result.messages);
        return false;
    }
    gs::Reflection reflection;
    std::string error;
    if (!gs::Reflect(result.spirv.data(), result.spirv.size(), reflection, error))
    {
        messages = "error: the module's reflection: " + error;
        return false;
    }
    std::vector<uint8_t> container;
    gs::WriteContainer(reflection, result.spirv.data(), result.spirv.size(), container);
    object.assign(container.begin(), container.end());
    messages = std::move(result.messages);
    return true;
}

// ---- cache files: u32 'DXL1', u32 source crc, u32 object size, u32 reflection size (0), u32 crc32(object),
// object ----

bool da_dxc_cache_read(pcstr file, u32 source_crc, xr_vector<u8>& object)
{
    if (!FS.exist(file))
        return false;
    IReader* reader = FS.r_open(file);
    if (!reader)
        return false;
    bool ok = false;
    if (reader->length() > 20 && reader->r_u32() == k_cache_magic && reader->r_u32() == source_crc)
    {
        const u32 object_size = reader->r_u32();
        const u32 reflection_size = reader->r_u32();
        const u32 saved_crc = reader->r_u32();
        const u8* data = static_cast<const u8*>(reader->pointer());
        // A file of the first container (a reflection part, no container v2) is a miss.
        if (object_size && !reflection_size && u64(object_size) == u64(reader->elapsed()) &&
            crc32(data, object_size) == saved_crc && gs::IsContainer(data, object_size))
        {
            object.assign(data, data + object_size);
            ok = true;
        }
    }
    FS.r_close(reader);
    return ok;
}

void da_dxc_cache_write(pcstr file, u32 source_crc, const xr_vector<u8>& object)
{
    IWriter* writer = FS.w_open(file);
    if (!writer)
        return;
    writer->w_u32(k_cache_magic);
    writer->w_u32(source_crc);
    writer->w_u32(u32(object.size()));
    writer->w_u32(0);
    writer->w_u32(crc32(object.data(), u32(object.size())));
    writer->w(object.data(), object.size());
    FS.w_close(writer);
}

// The first container's cache is never read again: removed at start.
void da_dxc_remove_old_cache()
{
    string_path folder;
    FS.update_path(folder, "$app_data_root$", "shaders_cache_grizzly" DELIMITER);
    xr_strcat(folder, k_old_cache_root);
    std::error_code ec;
    const std::filesystem::path path(folder);
    if (!std::filesystem::is_directory(path, ec))
        return;
    const std::uintmax_t removed = std::filesystem::remove_all(path, ec);
    if (ec)
        Msg("! [dxc] the old shader cache %s was not removed: %s", folder, ec.message().c_str());
    else
        Msg("* [dxc] the old shader cache %s was removed (%u entries)", folder, u32(removed));
}

// The release's pack keeps the folder it was built in: the one of this device class (shader model, wave lanes,
// min16 and -dxc_plain), whatever compiler tag it was built with. Its files are checked by their source CRC.
void da_dxc_find_pack()
{
    g_dxc.pack_dir[0] = 0;
    if (strstr(Core.Params, "-no_shader_pack"))
        return;
    string_path root, relative;
    xr_sprintf(relative, "shaders_cache_pack" DELIMITER "%s" DELIMITER, k_pack_root);
    FS.update_path(root, "$game_data$", relative);
    xr_strlwr(root);
    string64 prefix;
    xr_sprintf(prefix, "sm%x-w%u-m%u-", g_dxc.engine_model, g_dxc.wave_lanes, g_dxc.min16 ? 16 : 32);
    xr_vector<pstr>* folders = FS.file_list_open(root, FS_ListFolders | FS_RootOnly);
    if (!folders)
        return;
    for (pstr entry : *folders)
    {
        xr_string name = entry;
        while (!name.empty() && (name.back() == '\\' || name.back() == '/'))
            name.pop_back();
        const bool plain = name.size() > 6 && name.compare(name.size() - 6, 6, "-plain") == 0;
        if (name.compare(0, xr_strlen(prefix), prefix) == 0 && plain == g_dxc.plain)
        {
            xr_sprintf(g_dxc.pack_dir, "%s" DELIMITER "%s" DELIMITER, k_pack_root, name.c_str());
            break;
        }
    }
    FS.file_list_close(folders);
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
    const u32 cached = g_stats.native_cached;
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
        request.target, g_stats.native_cached != cached ? "from the cache" : "compiled", u32(object.size()), bindings,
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

    g_dxc.engine_model = std::min(g_dxc.native_model, k_engine_model_cap);
    g_dxc.wave_lanes = native.waveOps ? native.waveLanesMin : 0;
    // min16float is RelaxedPrecision in SPIR-V: drivers keep full precision where 16 bits do not pay.
    g_dxc.min16 = true;
    g_dxc.fp16 = native.native16Bit;
#ifdef DEBUG
    g_dxc.flags |= gs::CompileSkipOptimization | gs::CompileDebugInfo;
#else
    g_dxc.flags |= gs::CompileOptimizeMore;
#endif
    // Source-level debugging in RenderDoc / Nsight.
    if (strstr(Core.Params, "-dxc_debug"))
        g_dxc.flags |= gs::CompileDebugInfo;
    if (strstr(Core.Params, "-shader_warnings_as_errors"))
        g_dxc.flags |= gs::CompileWarningsAsErrors;
    // The wave, quad and min16 paths of the engine shaders off (dxc.md 6.4): their A/B inside one
    // binary, and the way around a driver that mishandles them. Native passes keep the macros.
    if (strstr(Core.Params, "-dxc_plain"))
        g_dxc.plain = true;
    xr_sprintf(g_dxc.engine_sm, "%X", g_dxc.engine_model);
    if (g_dxc.wave_lanes)
        xr_sprintf(g_dxc.wave, "%u", g_dxc.wave_lanes);

    // The tag names everything that changes the bytecode: compiler version, arguments, flags, container.
    pcstr version = gs::CompilerVersion();
    u32 crc = crc32(version, u32(xr_strlen(version)));
    {
        u32 count = 0;
        const wchar_t* const* library = gs::CompileArguments(count);
        for (u32 i = 0; i < count; ++i)
            crc = crc32(library[i], u32(wcslen(library[i]) * sizeof(wchar_t)), crc);
    }
    for (const wchar_t* arg : k_engine_args)
        crc = crc32(arg, u32(wcslen(arg) * sizeof(wchar_t)), crc);
    for (const wchar_t* arg : k_native_args)
        crc = crc32(arg, u32(wcslen(arg) * sizeof(wchar_t)), crc);
    const u32 container = gs::kContainerVersion;
    crc = crc32(&container, sizeof(container), crc);
    crc = crc32(&g_dxc.flags, sizeof(g_dxc.flags), crc);
    // TEMP-DIAG: the speed wave's switches (gvk_switch.h); a full set leaves the tag as it was.
    if (const u32 switches = gvk_switch::mask(); switches != gvk_switch::All)
    {
        crc = crc32(&switches, sizeof(switches), crc);
        Msg("* [gvk] speed switches: %04x of %04x", switches, u32(gvk_switch::All));
    }
    xr_sprintf(g_dxc.tag, "sm%X-w%u-m%u-%08x", g_dxc.engine_model, g_dxc.wave_lanes, g_dxc.min16 ? 16 : 32, crc);

    g_dxc.engine = true;
    xr_sprintf(g_dxc.cache_dir, "%s" DELIMITER "%s%s" DELIMITER, k_cache_root, g_dxc.tag, g_dxc.plain ? "-plain" : "");
    da_dxc_remove_old_cache();
    da_dxc_find_pack();

    const u32 device_model = g_dxc.native_model;
    if (g_dxc.wave_lanes)
    {
        Msg("* [dxc] dxcompiler %s, engine shaders SM %u.%u (device %u.%u), waves %u-%u, min16 %s", version,
            g_dxc.engine_model >> 4, g_dxc.engine_model & 0xF, device_model >> 4, device_model & 0xF,
            native.waveLanesMin, native.waveLanesMax, g_dxc.min16 ? "yes" : "no");
    }
    else
    {
        Msg("* [dxc] dxcompiler %s, engine shaders SM %u.%u (device %u.%u), no wave ops, min16 %s", version,
            g_dxc.engine_model >> 4, g_dxc.engine_model & 0xF, device_model >> 4, device_model & 0xF,
            g_dxc.min16 ? "yes" : "no");
    }
    Msg("* [dxc] shader cache %s, pack %s", g_dxc.cache_dir, g_dxc.pack_dir[0] ? g_dxc.pack_dir : "none");
    if (g_dxc.plain)
        Msg("* [dxc] -dxc_plain: engine shaders without the wave, quad and min16 paths");
    da_dxc_selftest();
}

bool da_dxc_active() { return g_dxc.engine; }

u32 da_dxc_shader_model() { return g_dxc.engine ? g_dxc.engine_model : 0; }

u32 da_dxc_native_model() { return g_dxc.native_model; }

pcstr da_dxc_cache_dir() { return g_dxc.cache_dir; }

pcstr da_dxc_pack_dir() { return g_dxc.pack_dir; }

void da_dxc_log_stats()
{
    const u32 compiled = g_stats.compiled, cached = g_stats.cached, failed = g_stats.failed;
    const u32 native_compiled = g_stats.native_compiled, native_cached = g_stats.native_cached,
              native_failed = g_stats.native_failed;
    string64 refused{}, native_errors{};
    if (failed)
        xr_sprintf(refused, ", %u refused", failed);
    if (native_failed)
        xr_sprintf(native_errors, ", %u failed", native_failed);
    if (g_dxc.engine)
    {
        Msg("* [dxc] shaders: %u compiled (%.1f s), %u cached%s; native %u compiled (%.1f s), %u cached%s", compiled,
            float(g_stats.compile_us) / 1e6f, cached, refused, native_compiled, float(g_stats.native_us) / 1e6f,
            native_cached, native_errors);
    }
    else if (native_compiled || native_cached || native_failed)
    {
        Msg("* [dxc] native shaders: %u compiled (%.1f s), %u cached%s", native_compiled,
            float(g_stats.native_us) / 1e6f, native_cached, native_errors);
    }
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

    const xr_string path = da_dxc_normalize(request.path);
    xr_string text;
    if (request.source)
        text = request.source;
    else if (IReader* file = da_dxc_open(path))
    {
        text.assign(static_cast<pcstr>(file->pointer()), file->length());
        FS.r_close(file);
    }
    else
    {
        Msg("! [dxc] native %s: file not found", path.c_str());
        ++g_stats.native_failed;
        return false;
    }

    u32 source_crc = 0;
    {
        xr_vector<xr_string> visited;
        da_dxc_native_crc(path, text.c_str(), text.size(), source_crc, visited);
    }
    const bool fp16 = (request.flags & DaDxcNative16BitTypes) && g_dxc.fp16;
    u32 key = crc32(request.target, u32(xr_strlen(request.target)));
    key = crc32(request.entry, u32(xr_strlen(request.entry)), key);
    key = crc32(&fp16, sizeof(fp16), key);
    for (u32 i = 0; i < request.define_count; ++i)
    {
        const DaDxcDefine& define = request.defines[i];
        if (!define.name)
            continue;
        key = crc32(define.name, u32(xr_strlen(define.name)), key);
        pcstr value = define.value ? define.value : "1";
        key = crc32("=", 1, key);
        key = crc32(value, u32(xr_strlen(value)), key);
    }

    string_path cache_file;
    {
        xr_string relative = path;
        for (char& c : relative)
        {
            if (c == '/')
                c = '\\';
        }
        string_path file;
        xr_sprintf(file, "shaders_cache_grizzly" DELIMITER "%s" DELIMITER "%s" DELIMITER "native" DELIMITER "%s.%s.%s" DELIMITER "%08x",
            k_cache_root, g_dxc.tag, relative.c_str(), request.entry, request.target, key);
        FS.update_path(cache_file, "$app_data_root$", file);
    }

    if (da_dxc_cache_read(cache_file, source_crc, bytecode))
    {
        ++g_stats.native_cached;
        return true;
    }

    string16 sm;
    xr_sprintf(sm, "%X", model);
    xr_vector<gs::Define> defines;
    defines.reserve(request.define_count + 6);
    for (u32 i = 0; i < request.define_count; ++i)
    {
        if (request.defines[i].name)
            defines.push_back({request.defines[i].name, request.defines[i].value});
    }
    defines.push_back({"GRIZZLY_DXC", "1"});
    defines.push_back({"GRIZZLY_VULKAN", "1"});
    // TEMP-DIAG: the speed wave's switches (gvk_switch.h).
    for (const gvk_switch::Macro& macro : gvk_switch::k_macros)
    {
        if (gvk_switch::on(macro.bit))
            defines.push_back({macro.name, "1"});
    }
    defines.push_back({"GRIZZLY_SM", sm});
    if (g_dxc.wave_lanes)
        defines.push_back({"GRIZZLY_WAVE_LANES", g_dxc.wave});
    if (g_dxc.min16)
        defines.push_back({"GRIZZLY_MIN16", "1"});
    defines.push_back({"SMAP_ARRAY", "1"});

    gs::CompileRequest compile;
    compile.source = text.c_str();
    compile.size = text.size();
    compile.name = path.c_str();
    compile.entry = request.entry;
    compile.target = request.target;
    compile.defines = defines.data();
    compile.defineCount = u32(defines.size());
    compile.flags = g_dxc.flags | (fp16 ? gs::Compile16BitTypes : 0u);
    compile.hlsl = 2021;
    compile.args = k_native_args;
    compile.argCount = u32(std::size(k_native_args));
    compile.include = &da_dxc_native_include;

    const u64 start = da_dxc_now_us();
    std::string messages;
    const bool ok = da_dxc_compile(compile, bytecode, messages);
    g_stats.native_us += da_dxc_now_us() - start;
    if (!ok)
    {
        ++g_stats.native_failed;
        Msg("! [dxc] native %s %s: %s", path.c_str(), request.target, da_dxc_first_error(messages).c_str());
        return false;
    }
    if (!messages.empty() && strstr(Core.Params, "-log_shader_warnings"))
        Msg("! [dxc] native %s %s warnings:\n%s", path.c_str(), request.target, messages.c_str());
    ++g_stats.native_compiled;
    da_dxc_cache_write(cache_file, source_crc, bytecode);
    return true;
}

bool da_dxc_compile_engine(pcstr name, const void* source, size_t size, const gvk::ShaderMacro* macros, pcstr entry,
    pcstr target, xr_vector<u8>& object, xr_string& error)
{
    object.clear();
    error.clear();
    if (!g_dxc.engine || !target || xr_strlen(target) < 2)
    {
        error = "DXC is off";
        return false;
    }
    const bool mesh = (target[0] == 'm' || target[0] == 'a') && target[1] == 's';
    if (mesh && g_dxc.engine_model < 0x65)
    {
        ++g_stats.failed;
        error = "mesh and amplification shaders need shader model 6.5";
        return false;
    }
    const u64 start = da_dxc_now_us();

    // The engine's macros and the session's; DXC's own preprocessor with the engine's includer.
    xr_vector<gs::Define> defines;
    for (const gvk::ShaderMacro* macro = macros; macro && macro->Name; ++macro)
        defines.push_back({macro->Name, macro->Definition ? macro->Definition : ""});
    defines.push_back({"GRIZZLY_DXC", "1"});
    // What has no Vulkan equivalent (pow2 tessellation partitioning) picks its nearest under it.
    defines.push_back({"GRIZZLY_VULKAN", "1"});
    // TEMP-DIAG: the speed wave's switches (gvk_switch.h).
    for (const gvk_switch::Macro& macro : gvk_switch::k_macros)
    {
        if (gvk_switch::on(macro.bit))
            defines.push_back({macro.name, "1"});
    }
    defines.push_back({"GRIZZLY_SM", g_dxc.engine_sm});
    if (g_dxc.wave_lanes && !g_dxc.plain)
        defines.push_back({"GRIZZLY_WAVE_LANES", g_dxc.wave});
    if (g_dxc.min16 && !g_dxc.plain)
        defines.push_back({"GRIZZLY_MIN16", "1"});

    // Stage letters of the engine's target, the session's model (vs_5_0 -> vs_6_6).
    string16 dxc_target;
    xr_sprintf(dxc_target, "%c%c_6_%u", target[0], target[1], g_dxc.engine_model & 0xF);

    // The source is named by its leaf: its own includes resolve from the shader root, as the cache key walks them.
    pcstr leaf = name;
    for (pcstr p = name; *p; ++p)
    {
        if (*p == '/' || *p == '\\')
            leaf = p + 1;
    }

    gs::CompileRequest compile;
    compile.source = static_cast<pcstr>(source);
    compile.size = size;
    compile.name = leaf;
    compile.entry = entry;
    compile.target = dxc_target;
    compile.defines = defines.data();
    compile.defineCount = u32(defines.size());
    compile.flags = g_dxc.flags;
    // New-only extensions (mesh, amplification) are written for 2021; the legacy base needs 2018.
    compile.hlsl = mesh ? 2021 : 2018;
    compile.args = k_engine_args;
    compile.argCount = u32(std::size(k_engine_args));
    compile.include = &da_dxc_engine_include;

    std::string messages;
    const bool ok = da_dxc_compile(compile, object, messages);
    g_stats.compile_us += da_dxc_now_us() - start;
    if (!ok)
    {
        ++g_stats.failed;
        error = da_dxc_first_error(messages);
        return false;
    }
    if (!messages.empty() && strstr(Core.Params, "-log_shader_warnings"))
        Msg("! [dxc] %s warnings:\n%s", name, messages.c_str());
    ++g_stats.compiled;
    return true;
}

bool da_dxc_cache_load(pcstr file, u32 source_crc, xr_vector<u8>& object)
{
    if (!da_dxc_cache_read(file, source_crc, object))
        return false;
    ++g_stats.cached;
    return true;
}

void da_dxc_cache_store(pcstr file, u32 source_crc, const xr_vector<u8>& object)
{
    da_dxc_cache_write(file, source_crc, object);
}

bool da_dxc_refused(pcstr file, u32 source_crc)
{
    const u64 key = da_dxc_refusal_key(file, source_crc);
    std::lock_guard lock(g_refusals_lock);
    return std::find(g_refusals.begin(), g_refusals.end(), key) != g_refusals.end();
}

void da_dxc_note_refusal(pcstr file, u32 source_crc)
{
    const u64 key = da_dxc_refusal_key(file, source_crc);
    std::lock_guard lock(g_refusals_lock);
    if (std::find(g_refusals.begin(), g_refusals.end(), key) == g_refusals.end())
        g_refusals.push_back(key);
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
} // namespace xray::render::RENDER_NAMESPACE
