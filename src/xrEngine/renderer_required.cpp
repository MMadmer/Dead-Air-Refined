// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "renderer_required.h"
#include "device.h"

#if defined(XR_PLATFORM_WINDOWS)
#include <setupapi.h>
#endif

namespace
{
bool russian_system()
{
#if defined(XR_PLATFORM_WINDOWS)
    switch (PRIMARYLANGID(GetUserDefaultUILanguage()))
    {
    case LANG_RUSSIAN:
    case LANG_UKRAINIAN:
    case LANG_BELARUSIAN:
        return true;
    default:
        return false;
    }
#else
    return false;
#endif
}

#if defined(XR_PLATFORM_WINDOWS)
std::wstring widen(pcstr text)
{
    const int length = MultiByteToWideChar(CP_ACP, 0, text, -1, nullptr, 0);
    if (length <= 1)
        return {};
    std::wstring wide(size_t(length - 1), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text, -1, wide.data(), length);
    return wide;
}

// Every graphics card present, as Windows names it: a laptop's integrated and discrete GPU alike. Only devices on
// the PCI bus count; the virtual displays of streaming and VR software are display adapters too.
std::wstring graphics_cards()
{
    // GUID_DEVCLASS_DISPLAY
    constexpr GUID display_class{ 0x4d36e968, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
    std::wstring cards;
    const HDEVINFO devices = SetupDiGetClassDevsW(&display_class, nullptr, nullptr, DIGCF_PRESENT);
    if (devices == INVALID_HANDLE_VALUE)
        return cards;
    SP_DEVINFO_DATA device{};
    device.cbSize = sizeof(device);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(devices, i, &device); ++i)
    {
        wchar_t instance[256]{};
        SetupDiGetDeviceInstanceIdW(devices, &device, instance, DWORD(std::size(instance)), nullptr);
        if (_wcsnicmp(instance, L"PCI\\", 4) != 0)
            continue;
        wchar_t name[256]{};
        if (!SetupDiGetDeviceRegistryPropertyW(devices, &device, SPDRP_DEVICEDESC, nullptr,
                reinterpret_cast<PBYTE>(name), sizeof(name) - sizeof(wchar_t), nullptr) || !name[0])
            continue;
        if (cards.find(name) != std::wstring::npos)
            continue;
        if (!cards.empty())
            cards += L", ";
        cards += name;
    }
    SetupDiDestroyDeviceInfoList(devices);
    return cards;
}
#endif

[[noreturn]] void show_and_exit(const wchar_t* text)
{
    FlushLog();
    // The device fails after the game's window is up: the message must not stand over a black window.
    if (Device.m_sdlWnd)
        SDL_HideWindow(Device.m_sdlWnd);
#if defined(XR_PLATFORM_WINDOWS)
    MessageBoxW(nullptr, text, L"Dead Air: Refined", MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
    TerminateProcess(GetCurrentProcess(), 1);
#else
    UNUSED(text);
#endif
    std::_Exit(1);
}
} // namespace

void renderer_vulkan_required(pcstr details)
{
    Msg("! The renderer cannot start: Vulkan 1.3 is not available (%s)", details);
#if defined(XR_PLATFORM_WINDOWS)
    const bool ru = russian_system();
    std::wstring card = graphics_cards();
    const bool several = card.find(L", ") != std::wstring::npos;
    if (card.empty())
        card = ru ? L"не определена" : L"unknown";
    std::wstring text = ru ?
        std::wstring(L"Для Dead Air: Refined нужна видеокарта с поддержкой Vulkan 1.3.\n\n") +
        (several ? L"Видеокарты: " : L"Видеокарта: ") + card + L"\nПодробности: " + widen(details) + L"\n\n"
        L"Обновите драйвер видеокарты с сайта её производителя и запустите игру снова.\n\n"
        L"Если игра не запускается и с новым драйвером, видеокарта не поддерживает Vulkan 1.3. Подходят NVIDIA "
        L"GeForce GTX 750 и новее, AMD Radeon RX 400 и новее, Intel HD Graphics 500 (Core 6-го поколения) и новее. "
        L"Через удалённый рабочий стол и в виртуальной машине Vulkan обычно недоступен." :
        std::wstring(L"Dead Air: Refined requires a graphics card that supports Vulkan 1.3.\n\n") +
        (several ? L"Graphics cards: " : L"Graphics card: ") + card + L"\nDetails: " + widen(details) + L"\n\n"
        L"Update the graphics driver from the card maker's website and start the game again.\n\n"
        L"If the game does not start with the latest driver either, the card does not support Vulkan 1.3. "
        L"NVIDIA GeForce GTX 750 and newer, AMD Radeon RX 400 and newer, and Intel HD Graphics 500 (6th generation "
        L"Core) and newer are supported. Remote desktop sessions and virtual machines usually provide no Vulkan.";
    show_and_exit(text.c_str());
#else
    show_and_exit(nullptr);
#endif
}

void renderer_files_damaged(pcstr details)
{
    Msg("! The renderer cannot start: %s", details);
#if defined(XR_PLATFORM_WINDOWS)
    const bool ru = russian_system();
    const std::wstring text = ru ?
        L"Файлы игры повреждены, рендер не запускается.\n\nПодробности: " + widen(details) +
        L"\n\nПереустановите игру." :
        L"The game files are damaged, the renderer cannot start.\n\nDetails: " + widen(details) +
        L"\n\nReinstall the game.";
    show_and_exit(text.c_str());
#else
    show_and_exit(nullptr);
#endif
}
