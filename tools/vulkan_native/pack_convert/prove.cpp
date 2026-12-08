// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The compiler proof (--prove-compile): shaders of the game of every stage compiled three ways from one source and
// one set of macros -
//   1. DXIL, whose reflection gives the register table of the first container,
//   2. SPIR-V with the arguments of the first container, renumbered from that table as the layer did at run time,
//   3. SPIR-V through xrVulkanShader's Compile (its registers assigned as Direct3D assigns them), used as it is -
// and the binding of every resource of 3 compared with its binding in 2. The reflection of 3 is also compared with the
// DXIL's, by the classes of the pack's check.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dxcapi.h>

#include "pack_convert.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace pack_convert
{
namespace
{
using namespace gvk::shader;

struct Case
{
    std::string file;
    std::string target;
};

// One or more of every stage the renderer compiles; the native passes are compiled the same way.
const Case kCases[] = {
    {"deffer_base_bump.vs", "vs_6_6"},
    {"particle.vs", "vs_6_6"},
    {"deffer_base_bump.ps", "ps_6_6"},
    {"accum_sun.ps", "ps_6_6"},
    {"combine_1.ps", "ps_6_6"},
    {"sky2.ps", "ps_6_6"},
    {"water.ps", "ps_6_6"},
    {"da_hzb.cs", "cs_6_6"},
    {"stub_default.cs", "cs_6_6"},
    {"deffer_detail_mesh.ms", "ms_6_6"},
    {"deffer_detail_cull.as", "as_6_6"},
    {"dx11/tess.hs", "hs_6_6"},
    {"dx11/tess.ds", "ds_6_6"},
};

// The macros of one plausible configuration of the engine (r4_shaders.cpp): enough for every listed file to compile.
constexpr Define kDefines[] = {
    {"GRIZZLY_DXC", "1"},
    {"GRIZZLY_VULKAN", "1"},
    {"GRIZZLY_SM", "66"},
    {"SM_5", "1"},
    {"SM_4_1", "1"},
    {"SKIN_NONE", "1"},
    {"USE_HWSMAP", "1"},
    {"FP16_FILTER", "1"},
    {"FP16_BLEND", "1"},
    {"USE_BRANCHING", "1"},
    {"USE_VTF", "1"},
    {"SMAP_size", "2048"},
    {"SMAP_ARRAY", "1"},
};

// The arguments of the first container's SPIR-V (vk_spirv.cpp, kSpirvArgs; da_dxc.cpp, da_dxc_spirv).
const wchar_t* const kLegacySpirv[] = {L"-spirv", L"-fspv-target-env=vulkan1.3", L"-fvk-use-dx-layout",
    L"-fvk-support-nonzero-base-vertex", L"-fvk-support-nonzero-base-instance", L"-fvk-use-dx-position-w",
    L"-fvk-b-shift", L"0", L"0", L"-fvk-t-shift", L"16", L"0", L"-fvk-s-shift", L"48", L"0", L"-fvk-u-shift", L"64",
    L"0", L"-Wno-vk-ignored-features", L"-Wno-vk-emulated-features", L"-D", L"GRIZZLY_SPIRV=1",
    L"-fspv-use-unknown-image-format"};
// The engine's arguments (da_dxc.cpp, k_engine_args); the DXIL compile alone keeps the legacy reservation.
const wchar_t* const kEngine[] = {L"-Zpr", L"-Wno-conversion", L"-Wno-for-redefinition", L"-Wno-effects-syntax"};

struct Root
{
    fs::path path;
};

bool ReadText(const fs::path& path, std::string& text)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return false;
    std::ostringstream s;
    s << file.rdbuf();
    text = s.str();
    return true;
}

// Includes resolve from the shader root, as the engine's includer resolves them.
// DXC names an include relative to the including file; the engine reads every name from the shader root
// (r4_shaders.cpp, includer), so the leading folders are dropped one at a time until a file is found.
bool Include(void* user, const char* file, std::string& text)
{
    const Root* root = static_cast<const Root*>(user);
    std::vector<fs::path> parts;
    for (const fs::path& part : Utf8Path(file).relative_path())
    {
        if (part != ".")
            parts.push_back(part);
    }
    for (size_t first = 0; first < parts.size(); ++first)
    {
        fs::path path = root->path;
        for (size_t i = first; i < parts.size(); ++i)
            path /= parts[i];
        if (ReadText(path, text))
            return true;
    }
    return false;
}

std::wstring Wide(const std::string& text)
{
    return Utf8Path(text).wstring();
}

// A compile straight through DXC (DXIL or the first container's SPIR-V) with DXC's include handler over the root.
// `knownFormat` leaves -fspv-use-unknown-image-format out, as the layer's second try does (da_dxc_spirv).
bool DirectCompile(const std::string& source, const Case& c, const fs::path& root, bool spirv, std::vector<uint8_t>& object,
    std::vector<uint8_t>& reflection, std::string& messages, bool knownFormat = false)
{
    static const auto create =
        reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(GetModuleHandleW(L"dxcompiler.dll"), "DxcCreateInstance"));
    IDxcCompiler3* compiler = nullptr;
    IDxcUtils* utils = nullptr;
    IDxcIncludeHandler* include = nullptr;
    if (!create || FAILED(create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))) ||
        FAILED(create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))) || FAILED(utils->CreateDefaultIncludeHandler(&include)))
    {
        messages = "no DXC";
        return false;
    }
    const bool mesh = c.target[0] == 'm' || c.target[0] == 'a';
    std::vector<std::wstring> text = {Wide(c.file), L"-E", L"main", L"-T", Wide(c.target), L"-HV", mesh ? L"2021" : L"2018",
        L"-I", root.wstring()};
    for (const Define& d : kDefines)
    {
        text.push_back(L"-D");
        text.push_back(Wide(d.name) + L"=" + Wide(d.value));
    }
    for (const wchar_t* a : kEngine)
        text.push_back(a);
    if (spirv)
    {
        for (const wchar_t* a : kLegacySpirv)
        {
            if (!knownFormat || wcscmp(a, L"-fspv-use-unknown-image-format"))
                text.push_back(a);
        }
    }
    else
    {
        text.push_back(L"-flegacy-resource-reservation");
        text.push_back(L"-Qstrip_reflect");
    }
    std::vector<LPCWSTR> args;
    for (const std::wstring& a : text)
        args.push_back(a.c_str());
    const DxcBuffer buffer{source.data(), source.size(), DXC_CP_UTF8};
    IDxcResult* result = nullptr;
    HRESULT status = E_FAIL;
    if (SUCCEEDED(compiler->Compile(&buffer, args.data(), UINT32(args.size()), include, IID_PPV_ARGS(&result))) && result)
        result->GetStatus(&status);
    if (result)
    {
        IDxcBlobUtf8* errors = nullptr;
        if (SUCCEEDED(result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr)) && errors)
            messages.assign(errors->GetStringPointer(), errors->GetStringLength());
        if (errors)
            errors->Release();
        IDxcBlob* blob = nullptr;
        if (SUCCEEDED(status) && SUCCEEDED(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&blob), nullptr)) && blob)
        {
            const auto* p = static_cast<const uint8_t*>(blob->GetBufferPointer());
            object.assign(p, p + blob->GetBufferSize());
            blob->Release();
        }
        blob = nullptr;
        if (SUCCEEDED(status) && result->HasOutput(DXC_OUT_REFLECTION) &&
            SUCCEEDED(result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&blob), nullptr)) && blob)
        {
            const auto* p = static_cast<const uint8_t*>(blob->GetBufferPointer());
            reflection.assign(p, p + blob->GetBufferSize());
            blob->Release();
        }
        result->Release();
    }
    include->Release();
    utils->Release();
    compiler->Release();
    return SUCCEEDED(status) && !object.empty();
}

uint8_t LegacyClass(ResourceClass cls)
{
    switch (cls)
    {
    case ResourceClass::CBuffer: return 0;
    case ResourceClass::Sampler: return 2;
    case ResourceClass::Uav: return 3;
    default: return 1;
    }
}

// The line of a compiler's messages that says the error ("In file included from" lines precede it).
std::string FirstLine(const std::string& text)
{
    const size_t error = text.find("error:");
    const size_t start = error == std::string::npos ? 0 : text.rfind('\n', error) + 1;
    const size_t end = text.find('\n', start);
    return text.substr(start, end == std::string::npos ? std::string::npos : end - start);
}
} // namespace

int ProveCompile(const std::string& rootText, bool all)
{
    const fs::path root = Utf8Path(rootText);
    Root user{root};
    std::vector<Case> cases(std::begin(kCases), std::end(kCases));
    if (all)
    {
        // Every source of a stage under the root; a source the macros above do not compile is skipped.
        cases.clear();
        std::error_code ec;
        for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        {
            const std::string extension = it->path().extension().string();
            if (it->is_regular_file() && extension.size() == 3 && std::string("vs ps gs hs ds cs ms as").find(extension.substr(1)) != std::string::npos)
                cases.push_back({fs::relative(it->path(), root).generic_string(), extension.substr(1) + "_6_6"});
        }
    }
    int failures = 0;
    size_t resources = 0, compared = 0, skipped = 0;
    std::map<std::string, size_t> twinDifferences;
    for (const Case& c : cases)
    {
        std::string source;
        if (!ReadText(root / Utf8Path(c.file), source))
        {
            std::printf("%-26s missing\n", c.file.c_str());
            ++failures;
            continue;
        }
        // 1. DXIL and its register table.
        std::vector<uint8_t> dxil, blob, legacyObject, unused;
        std::string messages;
        if (!DirectCompile(source, c, root, false, dxil, blob, messages))
        {
            if (all)
            {
                ++skipped;
                continue;
            }
            std::printf("%-26s DXIL failed: %s\n", c.file.c_str(), FirstLine(messages).c_str());
            ++failures;
            continue;
        }
        TwinReflector twin;
        Reflection twinReflection;
        std::string error;
        const bool mesh = c.target[0] == 'm' || c.target[0] == 'a';
        const Stage stage = c.target[0] == 'v' ? Stage::Vertex : c.target[0] == 'p' ? Stage::Pixel :
            c.target[0] == 'c'                 ? Stage::Compute : c.target[0] == 'm' ? Stage::Mesh :
            c.target[0] == 'a'                 ? Stage::Task : c.target[0] == 'h' ? Stage::Hull : Stage::Domain;
        if (!twin.Reflect(blob, stage, twinReflection, error))
        {
            std::printf("%-26s DXIL reflection failed: %s\n", c.file.c_str(), error.c_str());
            ++failures;
            continue;
        }
        std::vector<LegacyBinding> table;
        for (const Resource& r : twinReflection.resources)
        {
            if (r.set != 0 || !r.count)
                continue;
            table.push_back({r.name, LegacyClass(r.cls), uint8_t(r.count), uint16_t(r.reg)});
        }
        // 2. The first container's SPIR-V, renumbered.
        bool legacyOk = DirectCompile(source, c, root, true, legacyObject, unused, messages);
        if (!legacyOk && messages.find("OpImageTexelPointer") != std::string::npos)
            legacyOk = DirectCompile(source, c, root, true, legacyObject, unused, messages, true);
        if (!legacyOk)
        {
            std::printf("%-26s SPIR-V (first container) failed: %s\n", c.file.c_str(), FirstLine(messages).c_str());
            ++failures;
            continue;
        }
        std::vector<uint32_t> legacy(legacyObject.size() / 4);
        std::memcpy(legacy.data(), legacyObject.data(), legacy.size() * 4);
        std::vector<std::string> unbound;
        Reflection legacyReflection;
        if (!Renumber(legacy, table, unbound, error) ||
            !Reflect(legacy.data(), legacy.size(), legacyReflection, error))
        {
            std::printf("%-26s renumbering failed: %s\n", c.file.c_str(), error.c_str());
            ++failures;
            continue;
        }
        // 3. The library's compile.
        CompileRequest request;
        request.source = source.data();
        request.size = source.size();
        request.name = c.file.c_str();
        request.entry = "main";
        request.target = c.target.c_str();
        request.defines = kDefines;
        request.defineCount = uint32_t(std::size(kDefines));
        request.hlsl = mesh ? 2021 : 2018;
        request.args = kEngine + 1; // -Zpr is the library's own
        request.argCount = uint32_t(std::size(kEngine) - 1);
        request.include = Include;
        request.user = &user;
        CompileResult result;
        Reflection reflection;
        if (!Compile(request, result) || !Reflect(result.spirv.data(), result.spirv.size(), reflection, error))
        {
            std::printf("%-26s library compile failed: %s%s\n", c.file.c_str(), FirstLine(result.messages).c_str(), error.c_str());
            ++failures;
            continue;
        }
        // The bindings by name.
        std::map<std::string, uint32_t> legacyBindings;
        for (const Resource& r : legacyReflection.resources)
        {
            if (r.aliasOf < 0)
                legacyBindings[r.name + (r.cls == ResourceClass::Counter ? "#counter" : "")] = r.binding;
        }
        size_t same = 0, differ = 0;
        std::string detail;
        for (const Resource& r : reflection.resources)
        {
            if (r.aliasOf >= 0)
                continue;
            const auto it = legacyBindings.find(r.name + (r.cls == ResourceClass::Counter ? "#counter" : ""));
            if (it != legacyBindings.end() && it->second == r.binding && r.binding == BindingBase(r.cls) + r.reg)
                ++same;
            else
            {
                ++differ;
                detail += " " + r.name + "=" + std::to_string(r.binding) + "/" +
                    (it == legacyBindings.end() ? std::string("absent") : std::to_string(it->second));
            }
            legacyBindings.erase(r.name + (r.cls == ResourceClass::Counter ? "#counter" : ""));
        }
        for (const auto& [name, binding] : legacyBindings)
        {
            ++differ;
            detail += " " + name + "=absent/" + std::to_string(binding);
        }
        std::vector<Difference> differences;
        Compare(reflection, twinReflection, differences, &twin.Unread());
        for (const Difference& d : differences)
        {
            ++twinDifferences[d.kind];
            if (!d.explained)
                std::printf("%-26s against the DXIL twin: %s: %s\n", c.file.c_str(), d.kind.c_str(), d.detail.c_str());
        }
        resources += same + differ;
        ++compared;
        if (!all || differ)
            std::printf("%-26s %s: %zu resources, %zu at class base + register as renumbered, %zu differ%s; %zu "
                        "differences to the DXIL twin\n",
                c.file.c_str(), StageName(reflection.stage), same + differ, same, differ, detail.c_str(),
                differences.size());
        if (differ)
            ++failures;
    }
    std::printf("proof: %zu shaders compiled three ways (%zu sources skipped), %zu resources, %d shaders differ or "
                "failed\n",
        compared, skipped, resources, failures);
    for (const auto& [kind, count] : twinDifferences)
        std::printf("  against the DXIL twin: %-44s %zu\n", kind.c_str(), count);
    return failures;
}
} // namespace pack_convert
