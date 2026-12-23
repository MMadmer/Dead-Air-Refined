// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Intel XeSS Super Resolution's runtime (da_xess.h).

#include "stdafx.h"

#include "da_xess.h"

#include <set>

namespace xray::render
{
namespace
{
constexpr const wchar_t* kXessDll = L"libxess.dll";
constexpr pcstr kXessDllName = "libxess.dll";

template <typename T>
bool take(HMODULE module, T& to, pcstr name)
{
    to = reinterpret_cast<T>(GetProcAddress(module, name));
    return to != nullptr;
}

HMODULE g_module{};
DaXess g_api{};
bool g_refused{}, g_told{};
// The extensions' names, which the device's creation reads after the DLL may be gone.
std::set<std::string> g_names;

bool open(DaXess& api)
{
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* slash = length && length < MAX_PATH ? wcsrchr(path, L'\\') : nullptr;
    if (!slash || wcscpy_s(slash + 1, MAX_PATH - size_t(slash + 1 - path), kXessDll))
        return false;
    g_module = LoadLibraryW(path);
    if (!g_module)
    {
        Msg("~ [XeSS] %s cannot be loaded (error %u): XeSS is off", kXessDllName, u32(GetLastError()));
        return false;
    }
    const bool ok = take(g_module, api.GetVersion, "xessGetVersion") && take(g_module, api.DestroyContext, "xessDestroyContext") &&
        take(g_module, api.SetVelocityScale, "xessSetVelocityScale") && take(g_module, api.SetJitterScale, "xessSetJitterScale") &&
        take(g_module, api.SetLoggingCallback, "xessSetLoggingCallback") && take(g_module, api.IsOptimalDriver, "xessIsOptimalDriver") &&
        take(g_module, api.CreateContext, "xessVKCreateContext") && take(g_module, api.Init, "xessVKInit") &&
        take(g_module, api.Execute, "xessVKExecute") &&
        take(g_module, api.RequiredInstanceExtensions, "xessVKGetRequiredInstanceExtensions") &&
        take(g_module, api.RequiredDeviceExtensions, "xessVKGetRequiredDeviceExtensions") &&
        take(g_module, api.RequiredDeviceFeatures, "xessVKGetRequiredDeviceFeatures");
    if (!ok)
    {
        Msg("! [XeSS] %s lacks entry points: XeSS is off", kXessDllName);
        return false;
    }
    api.GetVersion(&api.version);
    if (!g_told)
        Msg("* [XeSS] %s %u.%u.%u ready", kXessDllName, api.version.major, api.version.minor, api.version.patch);
    g_told = true;
    return true;
}

const DaXess* load()
{
    if (!g_module && !g_refused)
        g_refused = !open(g_api);
    return g_refused ? nullptr : &g_api;
}

bool g_vk_device_ready{};
} // namespace

const DaXess* da_xess() { return load(); }

void da_xess_unload()
{
    if (!g_module || g_refused)
        return;
    FreeLibrary(g_module);
    g_module = nullptr;
    g_api = {};
}

xess_quality_settings_t da_xess_quality(int quality)
{
    static constexpr xess_quality_settings_t settings[] = { XESS_QUALITY_SETTING_AA, XESS_QUALITY_SETTING_AA,
        XESS_QUALITY_SETTING_ULTRA_QUALITY_PLUS, XESS_QUALITY_SETTING_ULTRA_QUALITY, XESS_QUALITY_SETTING_QUALITY,
        XESS_QUALITY_SETTING_BALANCED, XESS_QUALITY_SETTING_PERFORMANCE, XESS_QUALITY_SETTING_ULTRA_PERFORMANCE };
    return settings[std::clamp(quality, 0, 7)];
}

void da_xess_vk_instance_extensions(std::vector<const char*>& out)
{
    const DaXess* xess = load();
    if (!xess)
        return;
    uint32_t count = 0, version = 0;
    const char* const* names = nullptr;
    const xess_result_t result = xess->RequiredInstanceExtensions(&count, &names, &version);
    if (result != XESS_RESULT_SUCCESS)
    {
        Msg("~ [XeSS] the Vulkan instance cannot have what XeSS needs (%d)", int(result));
        return;
    }
    // (One asked twice is asked once.)
    for (uint32_t i = 0; i < count; ++i)
    {
        if (std::none_of(out.begin(), out.end(), [&](const char* n) { return !strcmp(n, names[i]); }))
            out.push_back(g_names.emplace(names[i]).first->c_str());
    }
}

void da_xess_vk_device_extensions(void* instance, void* physicalDevice, std::vector<const char*>& out)
{
    g_vk_device_ready = false;
    const DaXess* xess = load();
    if (!xess || !instance || !physicalDevice)
        return;
    uint32_t count = 0;
    const char* const* names = nullptr;
    const xess_result_t result = xess->RequiredDeviceExtensions(static_cast<VkInstance>(instance),
        static_cast<VkPhysicalDevice>(physicalDevice), &count, &names);
    if (result != XESS_RESULT_SUCCESS)
    {
        Msg("~ [XeSS] this Vulkan device lacks what XeSS needs (%d): XeSS is off on Vulkan", int(result));
        return;
    }
    for (uint32_t i = 0; i < count; ++i)
        out.push_back(g_names.emplace(names[i]).first->c_str());
}

void* da_xess_vk_device_features(void* instance, void* physicalDevice, void* features2)
{
    g_vk_device_ready = false;
    const DaXess* xess = load();
    if (!xess || !instance || !physicalDevice || !features2)
        return nullptr;
    // XeSS writes the features it needs into the chain it is given and adds the structures the chain lacks; the head
    // it hands back is the chain vkCreateDevice gets.
    void* chain = features2;
    const xess_result_t result = xess->RequiredDeviceFeatures(static_cast<VkInstance>(instance),
        static_cast<VkPhysicalDevice>(physicalDevice), &chain);
    if (result != XESS_RESULT_SUCCESS || !chain)
    {
        Msg("~ [XeSS] this Vulkan device lacks the features XeSS needs (%d): XeSS is off on Vulkan", int(result));
        return nullptr;
    }
    g_vk_device_ready = true;
    return chain;
}

bool da_xess_vk_device_ready() { return g_vk_device_ready; }
} // namespace xray::render
