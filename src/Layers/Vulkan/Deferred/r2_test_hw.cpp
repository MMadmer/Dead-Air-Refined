#include "stdafx.h"

#include "Layers/Vulkan/Core/gvk_system.h"
#include "xrCore/ProductVersion.h"
#include "xrCore/Platform/File.h"
#include "xrCore/DiskFiles.h"

#include "Layers/Vulkan/Core/gvk_caps.h"

#include <filesystem>

namespace xray::render
{
namespace
{
constexpr u32 HARDWARE_CACHE_MAGIC = 0x31434852;
constexpr u32 HARDWARE_CACHE_VERSION = 1;

bool GetHardwareSignature(u32& signature)
{
    const auto& adapters = gvk::Adapters();
    if (adapters.empty())
        return false;

    signature = crc32(&HARDWARE_CACHE_VERSION, sizeof(HARDWARE_CACHE_VERSION));
    for (gvk::AdapterDesc description : adapters)
    {
        description.Id = {}; // another one at every boot
        signature = crc32(&description, sizeof(description), signature);
    }
    const u32 adapterCount = u32(adapters.size());
    signature = crc32(&adapterCount, sizeof(adapterCount), signature);
    return true;
}

// Whether the cache holds a passed probe for this signature.
bool HasCachedPass(pcstr cachePath, u32 signature)
{
    IReader* reader = FS.r_open(cachePath);
    if (!reader)
        return false;

    bool passed = reader->elapsed() == static_cast<intptr_t>(sizeof(u32) * 4);
    passed = passed && reader->r_u32() == HARDWARE_CACHE_MAGIC;
    passed = passed && reader->r_u32() == HARDWARE_CACHE_VERSION;
    passed = passed && reader->r_u32() == signature;
    passed = passed && reader->r_u32() == 1 && reader->eof();
    FS.r_close(reader);
    return passed;
}

void SaveCachedPass(pcstr cachePath, u32 signature)
{
    CMemoryWriter writer;
    writer.w_u32(HARDWARE_CACHE_MAGIC);
    writer.w_u32(HARDWARE_CACHE_VERSION);
    writer.w_u32(signature);
    writer.w_u32(1);
    writer.save_to(cachePath);
}
}

namespace
{
// Vulkan's library of the system; a driver update changes the hardware signature already.
u32 GetVulkanRuntimeSignature(u32 signature)
{
    if (const auto library = Platform::file_info(gvk::LoaderFile().c_str()))
    {
        signature = crc32(&library->size, sizeof(library->size), signature);
        signature = crc32(&library->modified, sizeof(library->modified), signature);
    }
    return signature;
}

// The Vulkan verdict, keyed by the hardware, the loader and the game version.
void GetVulkanCache(string_path& cachePath, u32& signature)
{
    constexpr u32 VULKAN_CACHE_VERSION = 1;

    FS.update_path(cachePath, "$app_data_root$", "render-hardware-vulkan.cache");
    signature = 0;
    GetHardwareSignature(signature);
    signature = crc32(&VULKAN_CACHE_VERSION, sizeof(VULKAN_CACHE_VERSION), GetVulkanRuntimeSignature(signature));
    signature = crc32(DAR_VERSION_STRING, sizeof(DAR_VERSION_STRING) - 1, signature);
}

// The verdicts the removed DirectX renderers kept: nothing reads them.
void RemoveOldCaches()
{
    for (pcstr name : {"render-hardware.cache", "render-hardware-d3d12.cache", "render-caps-d3d12.cache"})
    {
        string_path path;
        FS.update_path(path, "$app_data_root$", name);
        std::error_code ec;
        if (std::filesystem::remove(DiskPath(path), ec))
            Msg("* the old renderer's cache %s was removed", path);
    }
}

bool ProbeVulkan(pstr reason, size_t reasonSize)
{
    // Adapter 0, the one the renderer creates its device on (CHW::CreateDevice).
    const auto& adapters = gvk::Adapters();
    if (adapters.empty())
    {
        xr_strcpy(reason, reasonSize, "no Vulkan adapter");
        return false;
    }
    return gvk::ProbeAdapter(adapters.front().Id, reason, reasonSize);
}
} // namespace

bool xrRender_test_vulkan(pstr reason, size_t reasonSize)
{
    reason[0] = 0;
    // Only a passed probe is kept: a failed one runs again for its reason, which the start shows the player.
    RemoveOldCaches();
    string_path cachePath;
    u32 signature;
    GetVulkanCache(cachePath, signature);
    if (HasCachedPass(cachePath, signature))
        return true;
    if (!ProbeVulkan(reason, reasonSize))
    {
        if (!reason[0])
            xr_strcpy(reason, reasonSize, "unknown reason");
        Msg("! Vulkan: not available on this system: %s", reason);
        return false;
    }
    Msg("* Vulkan: available");
    SaveCachedPass(cachePath, signature);
    return true;
}
} // namespace xray::render
