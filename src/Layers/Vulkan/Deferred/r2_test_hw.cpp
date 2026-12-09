#include "stdafx.h"

#include "xrEngine/XR_IOConsole.h"
#include "Layers/Vulkan/Core/gvk_system.h"
#include "xrEngine/xr_ioc_cmd.h"

#include "da_upscaler.h"
#include "da_native_caps.h"
#include "xrCore/ProductVersion.h"

#include "Layers/Vulkan/Core/vk_api.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
constexpr u32 HARDWARE_CACHE_MAGIC = 0x31434852;
constexpr u32 HARDWARE_CACHE_VERSION = 1;

bool GetHardwareSignature(u32& signature)
{
    std::vector<gvk::AdapterDesc> adapters;
    if (!gvk::EnumerateAdapters(adapters) || adapters.empty())
        return false;

    signature = crc32(&HARDWARE_CACHE_VERSION, sizeof(HARDWARE_CACHE_VERSION));
    for (const gvk::AdapterDesc& description : adapters)
        signature = crc32(&description, sizeof(description), signature);
    const u32 adapterCount = u32(adapters.size());
    signature = crc32(&adapterCount, sizeof(adapterCount), signature);
    return true;
}

bool LoadHardwareCache(pcstr cachePath, u32 signature, BOOL& result)
{
    IReader* reader = FS.r_open(cachePath);
    if (!reader)
        return false;

    bool valid = reader->elapsed() == static_cast<intptr_t>(sizeof(u32) * 4);
    u32 cachedResult = 0;
    if (valid)
    {
        valid = reader->r_u32() == HARDWARE_CACHE_MAGIC;
        valid = valid && reader->r_u32() == HARDWARE_CACHE_VERSION;
        valid = valid && reader->r_u32() == signature;
        cachedResult = reader->r_u32();
        valid = valid && cachedResult <= 2 && reader->eof();
    }
    FS.r_close(reader);

    if (!valid)
        return false;

    result = static_cast<BOOL>(cachedResult);
    return true;
}

void SaveHardwareCache(pcstr cachePath, u32 signature, BOOL result)
{
    CMemoryWriter writer;
    writer.w_u32(HARDWARE_CACHE_MAGIC);
    writer.w_u32(HARDWARE_CACHE_VERSION);
    writer.w_u32(signature);
    writer.w_u32(static_cast<u32>(result));

    xr_string temporaryPath = cachePath;
    temporaryPath += ".tmp";
    if (writer.save_to(temporaryPath.c_str()))
        FS.file_rename(temporaryPath.c_str(), cachePath, true);
}
}

namespace
{
// r__caps "dx12": the DirectX 12 mode made the engine's renderer list (xrRender_R5's probe
// passed). Both modules read the same list, so the DX11 menu knows it too.
void render_caps_dx12(UpscalerCaps& caps)
{
    IConsole_Command* renderer = Console ? Console->GetCommand("renderer") : nullptr;
    if (!renderer)
        return;
    IConsole_Command::TInfo modes;
    renderer->Info(modes);
    caps.dx12 = strstr(modes, "renderer_r5") != nullptr;
    caps.vk = strstr(modes, "renderer_r6") != nullptr;
}

const struct render_caps_dx12_registrar
{
    render_caps_dx12_registrar() { da_upscaler_register_caps_hook(&render_caps_dx12); }
} s_render_caps_dx12;
} // namespace


namespace
{
// The Vulkan loader of the system; a driver update changes the hardware signature already.
u32 GetVulkanRuntimeSignature(u32 signature)
{
    wchar_t path[MAX_PATH]{};
    const UINT length = GetSystemDirectoryW(path, MAX_PATH);
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (length && length < MAX_PATH && wcscat_s(path, L"\\vulkan-1.dll") == 0 &&
        GetFileAttributesExW(path, GetFileExInfoStandard, &data))
    {
        signature = crc32(&data.nFileSizeLow, sizeof(data.nFileSizeLow), signature);
        signature = crc32(&data.ftLastWriteTime, sizeof(data.ftLastWriteTime), signature);
    }
    return signature;
}

// The Vulkan verdict next to the DirectX 12 one, keyed the same way (hardware, loader, game version).
bool GetVulkanCache(string_path& cachePath, u32& signature)
{
    constexpr u32 VULKAN_CACHE_VERSION = 1;

    FS.update_path(cachePath, "$app_data_root$", "render-hardware-vulkan.cache");
    signature = 0;
    GetHardwareSignature(signature);
    signature = crc32(&VULKAN_CACHE_VERSION, sizeof(VULKAN_CACHE_VERSION), GetVulkanRuntimeSignature(signature));
    signature = crc32(DAR_VERSION_STRING, sizeof(DAR_VERSION_STRING) - 1, signature);
    return true;
}

bool ProbeVulkan(string256& reason)
{
    // Adapter 0, the one the renderer creates its device on (dx11HW.cpp CreateD3D).
    std::vector<gvk::AdapterDesc> adapters;
    if (!gvk::EnumerateAdapters(adapters) || adapters.empty())
    {
        xr_strcpy(reason, "no Vulkan adapter");
        return false;
    }
    return gvk::ProbeAdapter(adapters.front().AdapterLuid, reason, sizeof(reason));
}
} // namespace

// The device or its swap chain failed on hardware that passed the probe: the next start leaves Vulkan
// off the mode list, so a saved choice falls back to DirectX 11 (Engine.cpp).
void xrRender_vulkan_failed()
{
    string_path cachePath;
    u32 signature;
    if (GetVulkanCache(cachePath, signature))
        SaveHardwareCache(cachePath, signature, FALSE);
}

bool xrRender_test_vulkan()
{
    ZoneScoped;

    string_path cachePath;
    u32 signature;
    const bool signatureAvailable = GetVulkanCache(cachePath, signature);
    BOOL result = FALSE;
    if (signatureAvailable && LoadHardwareCache(cachePath, signature, result))
    {
        if (!result)
            Msg("* Vulkan: not available on this system (cached)");
        return result != FALSE;
    }
    string256 reason{};
    result = ProbeVulkan(reason) ? TRUE : FALSE;
    if (result)
        Msg("* Vulkan: available");
    else
        Msg("* Vulkan: not available on this system: %s", reason[0] ? reason : "unknown reason");
    if (signatureAvailable)
        SaveHardwareCache(cachePath, signature, result);
    return result != FALSE;
}
} // namespace xray::render::RENDER_NAMESPACE
