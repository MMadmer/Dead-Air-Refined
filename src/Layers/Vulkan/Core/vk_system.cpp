// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// gvk::Adapters (gvk_system.h): the Vulkan physical devices, named and dated by the display driver's own
// entries in the device registry.
#include "gvk_system.h"

#include "vk_loader.h"

#include "xrCore/Platform/Thread.h"

#include <setupapi.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <thread>

namespace gvk
{
namespace
{
// GUID_DEVCLASS_DISPLAY.
constexpr GUID kDisplayClass = {0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};

// What the display driver states about one adapter.
struct DriverEntry
{
    UINT vendorId = 0, deviceId = 0, subSysId = 0, revision = 0;
    WCHAR description[128]{};
    LARGE_INTEGER version{};
    UINT64 memory = 0; // HardwareInformation.qwMemorySize or MemorySize; zero when absent
    bool taken = false;
};

// "PCI\VEN_10DE&DEV_2704&SUBSYS_40BF1458&REV_A1": the hexadecimal number after `key`.
UINT HardwareIdField(const wchar_t* id, const wchar_t* key)
{
    const wchar_t* at = std::wcsstr(id, key);
    return at ? UINT(std::wcstoul(at + std::wcslen(key), nullptr, 16)) : 0;
}

// "32.0.15.6094" as four 16-bit parts, the first in the highest.
LARGE_INTEGER ParseDriverVersion(const wchar_t* text)
{
    LARGE_INTEGER version{};
    UINT64 packed = 0;
    const wchar_t* at = text;
    for (int part = 0; part < 4; ++part)
    {
        wchar_t* end = nullptr;
        const unsigned long value = std::wcstoul(at, &end, 10);
        if (end == at)
            return version;
        packed = (packed << 16) | (value & 0xffff);
        at = *end == L'.' ? end + 1 : end;
    }
    version.QuadPart = LONGLONG(packed);
    return version;
}

std::vector<DriverEntry> ReadDriverEntries()
{
    std::vector<DriverEntry> entries;
    const HDEVINFO set = SetupDiGetClassDevsW(&kDisplayClass, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return entries;
    SP_DEVINFO_DATA device{sizeof(SP_DEVINFO_DATA)};
    for (DWORD index = 0; SetupDiEnumDeviceInfo(set, index, &device); ++index)
    {
        DriverEntry entry;
        WCHAR ids[1024]{};
        if (SetupDiGetDeviceRegistryPropertyW(set, &device, SPDRP_HARDWAREID, nullptr, reinterpret_cast<BYTE*>(ids),
                sizeof(ids) - sizeof(WCHAR), nullptr))
        {
            entry.vendorId = HardwareIdField(ids, L"VEN_");
            entry.deviceId = HardwareIdField(ids, L"DEV_");
            entry.subSysId = HardwareIdField(ids, L"SUBSYS_");
            entry.revision = HardwareIdField(ids, L"REV_");
        }
        const HKEY key = SetupDiOpenDevRegKey(set, &device, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
        if (key != INVALID_HANDLE_VALUE)
        {
            DWORD size = sizeof(entry.description) - sizeof(WCHAR);
            if (RegQueryValueExW(key, L"DriverDesc", nullptr, nullptr, reinterpret_cast<BYTE*>(entry.description), &size) !=
                ERROR_SUCCESS)
                entry.description[0] = 0;
            WCHAR version[64]{};
            size = sizeof(version) - sizeof(WCHAR);
            if (RegQueryValueExW(key, L"DriverVersion", nullptr, nullptr, reinterpret_cast<BYTE*>(version), &size) ==
                ERROR_SUCCESS)
                entry.version = ParseDriverVersion(version);
            UINT64 memory = 0;
            size = sizeof(memory);
            if (RegQueryValueExW(key, L"HardwareInformation.qwMemorySize", nullptr, nullptr, reinterpret_cast<BYTE*>(&memory),
                    &size) == ERROR_SUCCESS && size == sizeof(UINT64))
                entry.memory = memory;
            else
            {
                DWORD memory32 = 0;
                size = sizeof(memory32);
                if (RegQueryValueExW(key, L"HardwareInformation.MemorySize", nullptr, nullptr,
                        reinterpret_cast<BYTE*>(&memory32), &size) == ERROR_SUCCESS && size == sizeof(DWORD))
                    entry.memory = memory32;
            }
            RegCloseKey(key);
        }
        if (!entry.description[0])
            SetupDiGetDeviceRegistryPropertyW(set, &device, SPDRP_DEVICEDESC, nullptr,
                reinterpret_cast<BYTE*>(entry.description), sizeof(entry.description) - sizeof(WCHAR), nullptr);
        entries.push_back(entry);
    }
    SetupDiDestroyDeviceInfoList(set);
    return entries;
}

struct AdapterList
{
    std::once_flag read;
    std::thread reader;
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
    UINT loaderVersion = VK_API_VERSION_1_0;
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

    UINT count = 0;
    api.vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    if (count)
        api.vkEnumeratePhysicalDevices(instance, &count, devices.data());
    devices.resize(count);

    std::vector<DriverEntry> drivers = ReadDriverEntries();
    for (VkPhysicalDevice physical : devices)
    {
        VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id};
        api.vkGetPhysicalDeviceProperties2(physical, &props);
        const VkPhysicalDeviceProperties& p = props.properties;

        AdapterDesc desc{};
        desc.VendorId = p.vendorID;
        desc.DeviceId = p.deviceID;
        if (id.deviceLUIDValid)
            std::memcpy(&desc.AdapterLuid, id.deviceLUID, sizeof(LUID));
        // A second driver over the same adapter (a layered implementation) lists it again.
        bool listed = false;
        for (const AdapterDesc& other : adapters)
            listed |= id.deviceLUIDValid && !std::memcmp(&other.AdapterLuid, &desc.AdapterLuid, sizeof(LUID));
        if (listed)
            continue;
        if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
            desc.Flags = ADAPTER_FLAG_SOFTWARE;

        VkPhysicalDeviceMemoryProperties memory{};
        api.vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        UINT64 local = 0, shared = 0;
        for (UINT heap = 0; heap < memory.memoryHeapCount; ++heap)
        {
            if (memory.memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                local = std::max<UINT64>(local, memory.memoryHeaps[heap].size);
            else
                shared += memory.memoryHeaps[heap].size;
        }
        // A device of system memory alone: its one heap is shared memory.
        if (!shared && p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
            shared = local;

        // The driver of the same chip not yet matched; a chip the system lists more often than its driver
        // (a display-only twin of an integrated adapter) shares the driver.
        DriverEntry* driver = nullptr;
        for (DriverEntry& entry : drivers)
        {
            if (entry.vendorId == p.vendorID && entry.deviceId == p.deviceID && (!driver || (driver->taken && !entry.taken)))
                driver = &entry;
        }
        if (driver)
        {
            driver->taken = true;
            desc.SubSysId = driver->subSysId;
            desc.Revision = driver->revision;
            desc.DriverVersion = driver->version;
            std::memcpy(desc.Description, driver->description, sizeof(desc.Description));
        }
        if (!desc.Description[0])
            MultiByteToWideChar(CP_UTF8, 0, p.deviceName, -1, desc.Description, int(std::size(desc.Description)) - 1);
        // A discrete adapter's own memory is its device-local heap; an integrated one has only what its driver states.
        desc.DedicatedVideoMemory = SIZE_T(p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? (driver ? driver->memory : 0) : local);
        desc.SharedSystemMemory = SIZE_T(shared);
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
    g_list.reader = std::thread([]
    {
        Platform::set_thread_name("Vulkan adapters");
        Adapters();
    });
}

void ReleaseAdapters()
{
    Adapters();
    if (g_list.instance)
        g_list.api.vkDestroyInstance(g_list.instance, nullptr);
    g_list.instance = VK_NULL_HANDLE;
}
} // namespace gvk
