// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Layers/Vulkan/Platform/DisplayDrivers.h"

#include "xrCore/Platform/WideText.h"

#include <windows.h>

#include <setupapi.h>

#include <cwchar>
#include <iterator>

namespace Platform
{
namespace
{
// GUID_DEVCLASS_DISPLAY.
constexpr GUID kDisplayClass = { 0x4d36e968, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

// "PCI\VEN_10DE&DEV_2704&SUBSYS_40BF1458&REV_A1": the hexadecimal number after `key`.
u32 number_after(const wchar_t* id, const wchar_t* key)
{
    const wchar_t* at = std::wcsstr(id, key);
    return at ? u32(std::wcstoul(at + std::wcslen(key), nullptr, 16)) : 0;
}

// "32.0.15.6094"; zero for a text that is no version.
u64 version_of(const wchar_t* text)
{
    u64 version = 0;
    for (int part = 0; part < 4; ++part)
    {
        wchar_t* end = nullptr;
        const unsigned long value = std::wcstoul(text, &end, 10);
        if (end == text)
            return 0;
        version = version << 16 | (value & 0xffff);
        text = *end == L'.' ? end + 1 : end;
    }
    return version;
}

// A value of the driver's key; false when it is not there or holds something else than `T`.
template <typename T>
bool read(const HKEY key, const wchar_t* name, T& value)
{
    DWORD size = sizeof(value);
    return RegQueryValueExW(key, name, nullptr, nullptr, reinterpret_cast<BYTE*>(&value), &size) == ERROR_SUCCESS && size == sizeof(value);
}
template <size_t Count>
bool read(const HKEY key, const wchar_t* name, wchar_t (&text)[Count])
{
    DWORD size = sizeof(text) - sizeof(wchar_t);
    text[0] = 0;
    if (RegQueryValueExW(key, name, nullptr, nullptr, reinterpret_cast<BYTE*>(text), &size) != ERROR_SUCCESS)
        return false;
    text[size / sizeof(wchar_t)] = 0;
    return true;
}
} // namespace

std::vector<DisplayDriver> display_drivers()
{
    std::vector<DisplayDriver> drivers;
    const HDEVINFO set = SetupDiGetClassDevsW(&kDisplayClass, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return drivers;
    SP_DEVINFO_DATA device{ sizeof(SP_DEVINFO_DATA) };
    const auto property = [&]<size_t Count>(const DWORD which, wchar_t (&text)[Count]) {
        return SetupDiGetDeviceRegistryPropertyW(set, &device, which, nullptr, reinterpret_cast<BYTE*>(text), sizeof(text) - sizeof(wchar_t), nullptr);
    };
    for (DWORD index = 0; SetupDiEnumDeviceInfo(set, index, &device); ++index)
    {
        DisplayDriver driver;
        wchar_t ids[1024]{}, name[128]{};
        if (property(SPDRP_HARDWAREID, ids))
        {
            driver.vendor = number_after(ids, L"VEN_");
            driver.device = number_after(ids, L"DEV_");
            driver.subsystem = number_after(ids, L"SUBSYS_");
            driver.revision = number_after(ids, L"REV_");
        }
        const HKEY key = SetupDiOpenDevRegKey(set, &device, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
        if (key != INVALID_HANDLE_VALUE)
        {
            read(key, L"DriverDesc", name);
            if (wchar_t version[64]; read(key, L"DriverVersion", version))
                driver.version = version_of(version);
            if (u32 small_number; !read(key, L"HardwareInformation.qwMemorySize", driver.memory))
                driver.memory = read(key, L"HardwareInformation.MemorySize", small_number) ? small_number : 0;
            RegCloseKey(key);
        }
        if (!name[0])
            property(SPDRP_DEVICEDESC, name);
        driver.name = NarrowAnsi(name);
        drivers.push_back(std::move(driver));
    }
    SetupDiDestroyDeviceInfoList(set);
    return drivers;
}
} // namespace Platform
