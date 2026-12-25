// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// gvk::Adapters (gvk_system.h): the Vulkan physical devices, named and dated by what the system knows of their drivers.
#include "gvk_system.h"

#include "vk_layer.h"

#include "Layers/Vulkan/Platform/DisplayDrivers.h"

#include "xrCore/Platform/Library.h"
#include "xrCore/Platform/Thread.h"
#include "xrCore/Threading/OwnThread.h"

#include <algorithm>
#include <cstring>
#include <mutex>

namespace gvk
{
bool impl::Is(const AdapterId& adapter, const VkPhysicalDeviceIDProperties& device)
{
    if (device.deviceLUIDValid && adapter.luid)
        return !std::memcmp(&adapter.luid, device.deviceLUID, sizeof(adapter.luid));
    return !std::memcmp(adapter.uuid.data(), device.deviceUUID, sizeof(device.deviceUUID));
}

namespace
{
struct AdapterList
{
    std::once_flag read;
    Threading::OwnThread reader;
    std::vector<AdapterDesc> adapters;
    impl::Api api; // a table of its own: a live device's functions stay as they are
    VkInstance instance = VK_NULL_HANDLE;

    ~AdapterList()
    {
        if (reader.joinable())
            reader.join();
    }
    void Read();
};
AdapterList g_list;

void AdapterList::Read()
{
    if (!impl::g_vk.LoadLoader())
        return;
    api = impl::g_vk;
    u32 loaderVersion = VK_API_VERSION_1_0;
    if (api.vkEnumerateInstanceVersion)
        api.vkEnumerateInstanceVersion(&loaderVersion);
    if (loaderVersion < VK_API_VERSION_1_1)
        return;
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    if (api.vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS)
        return;
    api.LoadInstance(instance);

    u32 count = 0;
    api.vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    if (count)
        api.vkEnumeratePhysicalDevices(instance, &count, devices.data());
    devices.resize(count);

    std::vector<Platform::DisplayDriver> drivers = Platform::display_drivers();
    std::vector<bool> taken(drivers.size());
    for (VkPhysicalDevice physical : devices)
    {
        // A driver that does not know the reordering leaves the value it was given.
        VkPhysicalDeviceRayTracingInvocationReorderPropertiesNV reorder{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_INVOCATION_REORDER_PROPERTIES_NV};
        reorder.rayTracingInvocationReorderReorderingHint = VK_RAY_TRACING_INVOCATION_REORDER_MODE_MAX_ENUM_EXT;
        VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES, &reorder};
        VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id};
        api.vkGetPhysicalDeviceProperties2(physical, &props);
        const VkPhysicalDeviceProperties& p = props.properties;

        AdapterDesc desc{};
        desc.VendorId = p.vendorID;
        desc.DeviceId = p.deviceID;
        if (id.deviceLUIDValid)
            std::memcpy(&desc.Id.luid, id.deviceLUID, sizeof(desc.Id.luid));
        std::copy_n(id.deviceUUID, desc.Id.uuid.size(), desc.Id.uuid.begin());
        // A second driver over the same adapter (a layered implementation) lists it again.
        if (std::ranges::any_of(adapters, [&](const AdapterDesc& other) { return impl::Is(other.Id, id); }))
            continue;
        if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
            desc.Flags = ADAPTER_FLAG_SOFTWARE;
        // The cards that reorder the rays of a shader begin with the RTX 40; the GTX have no units for DLSS.
        if (p.vendorID == 0x10DE && std::strstr(p.deviceName, "RTX") &&
            reorder.rayTracingInvocationReorderReorderingHint == VK_RAY_TRACING_INVOCATION_REORDER_MODE_NONE_NV)
            desc.Flags |= ADAPTER_FLAG_RTX_20_30;

        VkPhysicalDeviceMemoryProperties memory{};
        api.vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        u64 local = 0, shared = 0;
        for (u32 heap = 0; heap < memory.memoryHeapCount; ++heap)
        {
            if (memory.memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                local = std::max<u64>(local, memory.memoryHeaps[heap].size);
            else
                shared += memory.memoryHeaps[heap].size;
        }
        // A device of system memory alone: its one heap is shared memory.
        if (!shared && p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
            shared = local;

        // The driver of the same chip not yet matched; a chip the system lists more often than its driver
        // (a display-only twin of an integrated adapter) shares the driver.
        const Platform::DisplayDriver* driver = nullptr;
        size_t which = 0;
        for (size_t i = 0; i < drivers.size(); ++i)
        {
            if (drivers[i].vendor == p.vendorID && drivers[i].device == p.deviceID && (!driver || (taken[which] && !taken[i])))
                driver = &drivers[which = i];
        }
        if (driver)
        {
            taken[which] = true;
            desc.SubSysId = driver->subsystem;
            desc.Revision = driver->revision;
            desc.DriverVersion = driver->version;
        }
        const std::string_view name = driver && !driver->name.empty() ? std::string_view(driver->name) : std::string_view(p.deviceName);
        name.copy(desc.Description, sizeof(desc.Description) - 1);
        // A discrete adapter's own memory is its device-local heap; an integrated one has only what its driver states.
        desc.DedicatedVideoMemory = size_t(p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? (driver ? driver->memory : 0) : local);
        desc.SharedSystemMemory = size_t(shared);
        adapters.push_back(desc);
    }
}
} // namespace

const std::vector<AdapterDesc>& Adapters()
{
    std::call_once(g_list.read, [] { g_list.Read(); });
    return g_list.adapters;
}

void StartAdapters()
{
    g_list.reader = Threading::OwnThread("Vulkan adapters", [] { Adapters(); });
}

std::string LoaderFile()
{
    return impl::g_vk.LoadLoader() ? Platform::file_of(reinterpret_cast<const void*>(impl::g_vk.vkGetInstanceProcAddr)).path : std::string();
}

void ReleaseAdapters()
{
    Adapters();
    if (g_list.instance)
        g_list.api.vkDestroyInstance(g_list.instance, nullptr);
    g_list.instance = VK_NULL_HANDLE;
}
} // namespace gvk
