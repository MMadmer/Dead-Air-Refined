// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The DXC front of the Vulkan renderer: HLSL to SPIR-V. dxcompiler.dll is loaded on the first compile by absolute path
// from the executable's folder (a copy found through the search path could be any version); dxil.dll is not needed,
// nothing here signs DXIL. This is the one translation unit of the renderer that names dxcapi.h.
//
// The arguments (CompileArguments) shift each register class far apart, so a register named in the source is told from
// one DXC picked; spirv::AssignRegisters then gives every resource of space 0 the binding class base plus the register
// the Direct3D compiler would give it (DXC's own choice for a resource without a register follows no class).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dxcapi.h>

#include "gvk_shader.h"
#include "gvk_spirv_reflect.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <string_view>
#include <unordered_set>

namespace gvk::shader
{
namespace
{
const wchar_t* const kArguments[] = {
    L"-spirv",
    L"-fspv-target-env=vulkan1.3",
    // Constant and structured buffer packing exactly as Direct3D's: the renderer writes constants at the offsets the
    // reflection reports, and the shaders were written for that layout.
    L"-fvk-use-dx-layout",
    // SV_VertexID and SV_InstanceID exclude the base vertex and instance, as in Direct3D.
    L"-fvk-support-nonzero-base-vertex",
    L"-fvk-support-nonzero-base-instance",
    // SV_Position.w in pixel shaders is w, not 1/w as FragCoord.w.
    L"-fvk-use-dx-position-w",
    // A named register arrives as its class's shift plus the register (spirv::kShiftCBuffer...); resources the shader
    // does not read stay in the module until their registers are reserved (spirv::AssignRegisters).
    L"-fspv-preserve-bindings",
    L"-fvk-b-shift", L"1000", L"0",
    L"-fvk-t-shift", L"2000", L"0",
    L"-fvk-s-shift", L"3000", L"0",
    L"-fvk-u-shift", L"4000", L"0",
    // Row-major matrices, as every shader of the game is written.
    L"-Zpr",
    // The SPIR-V paths of the shaders (da_raw_buffer.h).
    L"-D", L"GRIZZLY_SPIRV=1",
    L"-Wno-vk-ignored-features",
    L"-Wno-vk-emulated-features",
    // RWTexture2D<float> is any single-channel UAV in Direct3D (R8, R16F, R32F...): storage images take the view's
    // format. Image atomics need theirs in the module: such a shader is compiled again without this (Compile).
    L"-fspv-use-unknown-image-format",
};
constexpr uint32_t kUnknownFormatArgument = uint32_t(std::size(kArguments)) - 1;

struct Library
{
    std::once_flag once;
    bool loaded = false;
    std::string reason;
    DxcCreateInstanceProc create = nullptr;
    char version[32]{};
} g_library;

// One compiler and one utils object per thread, never released: dxcompiler.dll stays loaded until the process ends.
struct Instances
{
    IDxcCompiler3* compiler = nullptr;
    IDxcUtils* utils = nullptr;
};
thread_local Instances t_instances;

template <class T>
void ReleaseCom(T*& p)
{
    if (p)
        p->Release();
    p = nullptr;
}

void Load(const wchar_t* folder)
{
    std::wstring path;
    if (folder && *folder)
        path = folder;
    else
    {
        wchar_t exe[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if (!length || length >= MAX_PATH)
        {
            g_library.reason = "the executable's folder is unknown";
            return;
        }
        path.assign(exe, length);
        path.resize(path.find_last_of(L"\\/") + 1);
    }
    if (!path.empty() && path.back() != L'\\' && path.back() != L'/')
        path += L'\\';
    path += L"dxcompiler.dll";
    const HMODULE module =
        LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module)
    {
        g_library.reason = "dxcompiler.dll is not loadable (error " + std::to_string(GetLastError()) + ")";
        return;
    }
    g_library.create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(module, "DxcCreateInstance"));
    if (!g_library.create)
    {
        g_library.reason = "dxcompiler.dll has no DxcCreateInstance";
        return;
    }
    IDxcCompiler3* compiler = nullptr;
    if (FAILED(g_library.create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))) || !compiler)
    {
        g_library.reason = "dxcompiler.dll made no compiler";
        return;
    }
    UINT32 major = 0, minor = 0, commits = 0;
    IDxcVersionInfo* info = nullptr;
    if (SUCCEEDED(compiler->QueryInterface(IID_PPV_ARGS(&info))) && info)
    {
        info->GetVersion(&major, &minor);
        IDxcVersionInfo2* info2 = nullptr;
        char* hash = nullptr;
        if (SUCCEEDED(info->QueryInterface(IID_PPV_ARGS(&info2))) && info2)
        {
            if (SUCCEEDED(info2->GetCommitInfo(&commits, &hash)) && hash)
                CoTaskMemFree(hash);
            info2->Release();
        }
        info->Release();
    }
    compiler->Release();
    // The file version of the release libraries: major.minor.0.commits.
    std::snprintf(g_library.version, sizeof(g_library.version), "%u.%u.0.%u", major, minor, commits);
    g_library.loaded = true;
}

bool ThreadInstances(Instances*& out)
{
    out = &t_instances;
    if (!g_library.loaded)
        return false;
    if (!t_instances.compiler && FAILED(g_library.create(CLSID_DxcCompiler, IID_PPV_ARGS(&t_instances.compiler))))
        t_instances.compiler = nullptr;
    if (!t_instances.utils && FAILED(g_library.create(CLSID_DxcUtils, IID_PPV_ARGS(&t_instances.utils))))
        t_instances.utils = nullptr;
    return t_instances.compiler && t_instances.utils;
}

std::wstring Widen(const char* text)
{
    std::wstring out;
    if (!text)
        return out;
    const int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    if (length > 1)
    {
        out.resize(size_t(length - 1));
        MultiByteToWideChar(CP_UTF8, 0, text, -1, out.data(), length);
    }
    return out;
}

std::string Narrow(const wchar_t* text)
{
    std::string out;
    if (!text)
        return out;
    const int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (length > 1)
    {
        out.resize(size_t(length - 1));
        WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), length, nullptr, nullptr);
    }
    return out;
}

// DXC reads UTF-8. Text that is not (cp1251 comments in shader files) gets every byte from 0x80 replaced; the
// identifiers are ASCII.
void MakeUtf8(std::string& text)
{
    const auto* p = reinterpret_cast<const uint8_t*>(text.data());
    const size_t size = text.size();
    bool valid = true;
    for (size_t i = 0; i < size && valid;)
    {
        const uint8_t c = p[i];
        const uint32_t extra = c < 0x80 ? 0 : (c >> 5) == 0x6 ? 1 : (c >> 4) == 0xE ? 2 : (c >> 3) == 0x1E ? 3 : 4;
        if (extra == 4 || i + extra >= size)
        {
            valid = false;
            break;
        }
        for (uint32_t k = 1; k <= extra; ++k)
            valid = valid && (p[i + k] >> 6) == 0x2;
        i += extra + 1;
    }
    if (valid)
        return;
    for (char& c : text)
    {
        if (uint8_t(c) >= 0x80)
            c = '?';
    }
}

// DXC offers include paths like ".\dir\.\file.h": forward slashes, no "./" parts.
std::string NormalizePath(std::string path)
{
    for (char& c : path)
    {
        if (c == '\\')
            c = '/';
    }
    for (size_t at; (at = path.find("/./")) != std::string::npos;)
        path.erase(at, 2);
    while (path.size() > 2 && path[0] == '.' && path[1] == '/')
        path.erase(0, 2);
    return path;
}

// #include through the caller's callback; lives on the compiling thread's stack for one compile.
class IncludeHandler final : public IDxcIncludeHandler
{
public:
    IncludeHandler(const CompileRequest& request, IDxcUtils* utils) : m_request(request), m_utils(utils) {}

    HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR fileName, IDxcBlob** includeSource) override
    {
        if (!includeSource)
            return E_POINTER;
        *includeSource = nullptr;
        try
        {
            const std::string path = NormalizePath(Narrow(fileName));
            std::string text;
            if (path.empty() || !m_request.include(m_request.user, path.c_str(), text))
                return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
            MakeUtf8(text);
            IDxcBlobEncoding* blob = nullptr;
            const HRESULT hr = m_utils->CreateBlob(text.data(), UINT32(text.size()), DXC_CP_UTF8, &blob);
            if (FAILED(hr))
                return hr;
            *includeSource = blob;
            return S_OK;
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override
    {
        if (!object)
            return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDxcIncludeHandler))
        {
            *object = static_cast<IDxcIncludeHandler*>(this);
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    // A stack object: DXC's references do not own it.
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }

private:
    const CompileRequest& m_request;
    IDxcUtils* m_utils;
};

// No C++ object with a destructor here: an access violation inside DXC becomes a failed compile.
HRESULT CompileGuarded(IDxcCompiler3* compiler, const DxcBuffer* source, LPCWSTR* args, UINT32 count,
    IDxcIncludeHandler* include, IDxcResult** result, DWORD* exception)
{
    __try
    {
        return compiler->Compile(source, args, count, include, __uuidof(IDxcResult), reinterpret_cast<void**>(result));
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        *exception = GetExceptionCode();
        return E_FAIL;
    }
}

// The value of a directive's line ("#  name value"), empty for any other line.
std::string_view Directive(std::string_view line, std::string_view name)
{
    const auto skip = [&line] { line.remove_prefix(std::min(line.find_first_not_of(" \t"), line.size())); };
    skip();
    if (!line.starts_with('#'))
        return {};
    line.remove_prefix(1);
    skip();
    if (!line.starts_with(name))
        return {};
    line.remove_prefix(name.size());
    skip();
    return line;
}

// CompileRequest::hlsl of zero. The preprocessor's conditions are ignored: a file a permutation leaves out counts.
uint32_t StatedLanguage(const CompileRequest& request)
{
    struct File
    {
        std::string folder;
        std::string text;
    };
    std::vector<File> todo;
    todo.push_back({ {}, std::string(request.source, request.size) });
    std::unordered_set<std::string> seen;
    while (!todo.empty())
    {
        const File file = std::move(todo.back());
        todo.pop_back();
        bool stated = false;
        for (std::string_view rest = file.text; !rest.empty();)
        {
            const size_t end = std::min(rest.find('\n'), rest.size());
            const std::string_view line = rest.substr(0, end);
            rest.remove_prefix(std::min(end + 1, rest.size()));

            if (const std::string_view pragma = Directive(line, "pragma"); pragma.starts_with("hlsl"))
            {
                stated |= pragma.find("2021") != std::string_view::npos;
                continue;
            }
            const std::string_view include = Directive(line, "include");
            if (include.empty() || !request.include || (include[0] != '"' && include[0] != '<'))
                continue;
            const size_t close = include.find(include[0] == '"' ? '"' : '>', 1);
            if (close == std::string_view::npos)
                continue;
            const std::string name(include.substr(1, close - 1));
            for (const std::string& path : { file.folder + name, name })
            {
                std::string text;
                if (!request.include(request.user, path.c_str(), text))
                    continue;
                if (seen.insert(path).second)
                    todo.push_back({ path.substr(0, path.find_last_of("/\\") + 1), std::move(text) });
                break;
            }
        }
        if (!stated)
            return 2018;
    }
    return 2021;
}

// One DXC run with the fixed arguments up to `fixedCount`.
bool Run(const CompileRequest& request, uint32_t fixedCount, CompileResult& result)
{
    Instances* dxc = nullptr;
    if (!ThreadInstances(dxc))
    {
        result.messages = "no DXC instance on this thread";
        return false;
    }
    std::string source(request.source, request.size);
    MakeUtf8(source);

    std::vector<std::wstring> text;
    text.reserve(16 + 2 * size_t(request.defineCount) + fixedCount + request.argCount);
    text.push_back(Widen(request.name ? request.name : "shader.hlsl"));
    if (request.entry)
    {
        text.push_back(L"-E");
        text.push_back(Widen(request.entry));
    }
    text.push_back(L"-T");
    text.push_back(Widen(request.target));
    text.push_back(L"-HV");
    text.push_back(std::to_wstring(request.hlsl ? request.hlsl : StatedLanguage(request)));
    for (uint32_t i = 0; i < request.defineCount; ++i)
    {
        const Define& define = request.defines[i];
        if (!define.name)
            continue;
        text.push_back(L"-D");
        text.push_back(Widen(define.name) + L"=" + (define.value ? Widen(define.value) : std::wstring(L"1")));
    }
    for (uint32_t i = 0; i < fixedCount; ++i)
        text.emplace_back(kArguments[i]);
    if (request.flags & CompileDebugInfo)
        text.push_back(L"-Zi");
    if (request.flags & Compile16BitTypes)
        text.push_back(L"-enable-16bit-types");
    if (request.flags & CompileWarningsAsErrors)
        text.push_back(L"-WX");
    if (request.flags & CompileSkipOptimization)
        text.push_back(L"-Od");
    if (request.flags & CompileOptimizeMore)
        text.push_back(L"-O3");
    if (request.flags & CompilePreprocessOnly)
        text.push_back(L"-P");
    for (uint32_t i = 0; i < request.argCount; ++i)
    {
        if (request.args[i])
            text.emplace_back(request.args[i]);
    }
    std::vector<LPCWSTR> args;
    args.reserve(text.size());
    for (const std::wstring& arg : text)
        args.push_back(arg.c_str());

    const DxcBuffer buffer{source.data(), source.size(), DXC_CP_UTF8};
    IncludeHandler handler(request, dxc->utils);
    IDxcResult* output = nullptr;
    DWORD exception = 0;
    const HRESULT hr = CompileGuarded(dxc->compiler, &buffer, args.data(), UINT32(args.size()),
        request.include ? &handler : nullptr, &output, &exception);
    if (exception)
    {
        // The instance may be broken after a crash inside it.
        t_instances.compiler = nullptr;
        char message[64];
        std::snprintf(message, sizeof(message), "DXC crashed (exception 0x%08lX)", exception);
        result.messages = message;
        ReleaseCom(output);
        return false;
    }
    if (FAILED(hr) || !output)
    {
        char message[48];
        std::snprintf(message, sizeof(message), "DXC failed (0x%08X)", unsigned(hr));
        result.messages = message;
        ReleaseCom(output);
        return false;
    }
    IDxcBlobUtf8* errors = nullptr;
    if (SUCCEEDED(output->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr)) && errors &&
        errors->GetStringLength())
        result.messages.assign(errors->GetStringPointer(), errors->GetStringLength());
    ReleaseCom(errors);
    HRESULT status = E_FAIL;
    output->GetStatus(&status);
    bool ok = SUCCEEDED(status);
    if (ok && (request.flags & CompilePreprocessOnly))
    {
        IDxcBlobUtf8* hlsl = nullptr;
        ok = SUCCEEDED(output->GetOutput(DXC_OUT_HLSL, IID_PPV_ARGS(&hlsl), nullptr)) && hlsl;
        if (ok)
            result.text.assign(hlsl->GetStringPointer(), hlsl->GetStringLength());
        ReleaseCom(hlsl);
    }
    else if (ok)
    {
        IDxcBlob* object = nullptr;
        ok = SUCCEEDED(output->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr)) && object &&
            object->GetBufferSize() >= 20 && object->GetBufferSize() % 4 == 0;
        if (ok)
        {
            const auto* words = static_cast<const uint32_t*>(object->GetBufferPointer());
            result.spirv.assign(words, words + object->GetBufferSize() / 4);
            std::string error;
            ok = spirv::AssignRegisters(result.spirv, error);
            if (!ok)
                result.messages += (result.messages.empty() ? "" : "\n") + error;
        }
        ReleaseCom(object);
    }
    ReleaseCom(output);
    return ok;
}
} // namespace

const wchar_t* const* CompileArguments(uint32_t& count)
{
    count = uint32_t(std::size(kArguments));
    return kArguments;
}

bool LoadCompiler(const wchar_t* folder, std::string& reason)
{
    std::call_once(g_library.once, [folder] { Load(folder); });
    reason = g_library.reason;
    return g_library.loaded;
}

const char* CompilerVersion()
{
    return g_library.loaded ? g_library.version : "";
}

bool Compile(const CompileRequest& request, CompileResult& result)
{
    result = {};
    std::string reason;
    if (!LoadCompiler(nullptr, reason))
    {
        result.messages = reason;
        return false;
    }
    if (!request.source || !request.target)
    {
        result.messages = "no source or target";
        return false;
    }
    try
    {
        if (Run(request, uint32_t(std::size(kArguments)), result))
            return true;
        // Image atomics need the image's format in the module.
        if (result.messages.find("OpImageTexelPointer") == std::string::npos)
            return false;
        result = {};
        return Run(request, kUnknownFormatArgument, result);
    }
    catch (const std::bad_alloc&)
    {
        result = {};
        result.messages = "out of memory";
        return false;
    }
}
} // namespace gvk::shader
