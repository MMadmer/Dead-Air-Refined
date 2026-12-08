// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Intel XeSS Super Resolution's runtime (da_xess.h).

#include "stdafx.h"

#include "da_xess.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
#if defined(XR_D3D12)
constexpr const wchar_t* kXessDll = L"libxess.dll";
constexpr pcstr kXessDllName = "libxess.dll";
#else
constexpr const wchar_t* kXessDll = L"libxess_dx11.dll";
constexpr pcstr kXessDllName = "libxess_dx11.dll";
#endif

template <typename T>
bool take(HMODULE module, T& to, pcstr name)
{
    to = reinterpret_cast<T>(GetProcAddress(module, name));
    return to != nullptr;
}

const DaXess* load()
{
    static DaXess api{};
    static const DaXess* loaded = []() -> const DaXess* {
        wchar_t path[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
        wchar_t* slash = length && length < MAX_PATH ? wcsrchr(path, L'\\') : nullptr;
        if (!slash || wcscpy_s(slash + 1, MAX_PATH - size_t(slash + 1 - path), kXessDll))
            return nullptr;
        const HMODULE module = LoadLibraryW(path);
        if (!module)
        {
            Msg("~ [XeSS] %s cannot be loaded (error %u): XeSS is off", kXessDllName, u32(GetLastError()));
            return nullptr;
        }
        bool ok = take(module, api.GetVersion, "xessGetVersion") && take(module, api.DestroyContext, "xessDestroyContext") &&
            take(module, api.SetVelocityScale, "xessSetVelocityScale") &&
            take(module, api.SetJitterScale, "xessSetJitterScale") &&
            take(module, api.SetLoggingCallback, "xessSetLoggingCallback") &&
            take(module, api.IsOptimalDriver, "xessIsOptimalDriver");
#if defined(XR_D3D12)
        ok = ok && take(module, api.CreateContext, "xessD3D12CreateContext") && take(module, api.Init, "xessD3D12Init") &&
            take(module, api.Execute, "xessD3D12Execute");
#else
        ok = ok && take(module, api.CreateContext, "xessD3D11CreateContext") && take(module, api.Init, "xessD3D11Init") &&
            take(module, api.Execute, "xessD3D11Execute");
#endif
        if (!ok)
        {
            Msg("! [XeSS] %s lacks entry points: XeSS is off", kXessDllName);
            return nullptr;
        }
        api.GetVersion(&api.version);
        Msg("* [XeSS] %s %u.%u.%u ready", kXessDllName, api.version.major, api.version.minor, api.version.patch);
        return &api;
    }();
    return loaded;
}

} // namespace

const DaXess* da_xess() { return load(); }

xess_quality_settings_t da_xess_quality(int quality)
{
    static constexpr xess_quality_settings_t settings[] = { XESS_QUALITY_SETTING_AA, XESS_QUALITY_SETTING_AA,
        XESS_QUALITY_SETTING_ULTRA_QUALITY_PLUS, XESS_QUALITY_SETTING_ULTRA_QUALITY, XESS_QUALITY_SETTING_QUALITY,
        XESS_QUALITY_SETTING_BALANCED, XESS_QUALITY_SETTING_PERFORMANCE, XESS_QUALITY_SETTING_ULTRA_PERFORMANCE };
    return settings[std::clamp(quality, 0, 7)];
}

} // namespace xray::render::RENDER_NAMESPACE
