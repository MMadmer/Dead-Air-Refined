// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrEngine/Platform/Window.h"

#include "xrCore/Platform/WideText.h"
#include "xrCore/Platform/Windows/Headers.h"

#include <SDL3/SDL.h>
#include <setupapi.h>

#include <utility>

namespace Platform
{
namespace
{
HWND handle(SDL_Window* window) { return static_cast<HWND>(system_window(window)); }
} // namespace

void* system_window(SDL_Window* window)
{
    return SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
}

u64 drawn_window() noexcept { return 0; }

void keep_windows_live() { DisableProcessWindowsGhosting(); }

bool on_window_thread(SDL_Window* window)
{
    const HWND target = window ? handle(window) : nullptr;
    return !target || GetWindowThreadProcessId(target, nullptr) == GetCurrentThreadId();
}

void ask_window(SDL_Window* window, const WindowChange change)
{
    // (Out of the way of whatever is shown next.)
    if (change == WindowChange::minimize)
        ClipCursor(nullptr);
    constexpr int kShow[] = {SW_MINIMIZE, SW_RESTORE, SW_HIDE};
    ShowWindowAsync(handle(window), kShow[static_cast<u8>(change)]);
}

// (SDL_WINDOW_UTILITY does it too, but a window made with it breaks ImGui's seamless transition.)
void keep_off_taskbar(SDL_Window* window)
{
    const HWND target = handle(window);
    SetWindowLongW(target, GWL_EXSTYLE, (GetWindowLongW(target, GWL_EXSTYLE) & ~WS_EX_APPWINDOW) | WS_EX_TOOLWINDOW);
}

void show_unfocused(SDL_Window* window) { ShowWindow(handle(window), SW_SHOWNA); }

void show_cursor(const bool show)
{
    // The system counts the calls, for each thread its own.
    static thread_local bool shown = true;
    if (std::exchange(shown, show) != show)
        ShowCursor(show);
}

// A laptop's integrated and discrete card alike. Only devices on the PCI bus count; the virtual displays of streaming and VR
// software are display adapters too.
std::string graphics_cards()
{
    // GUID_DEVCLASS_DISPLAY
    constexpr GUID display_class{0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
    std::wstring cards;
    const HDEVINFO devices = SetupDiGetClassDevsW(&display_class, nullptr, nullptr, DIGCF_PRESENT);
    if (devices == INVALID_HANDLE_VALUE)
        return {};
    SP_DEVINFO_DATA device{};
    device.cbSize = sizeof(device);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(devices, i, &device); ++i)
    {
        wchar_t instance[256]{};
        SetupDiGetDeviceInstanceIdW(devices, &device, instance, DWORD(std::size(instance)), nullptr);
        if (_wcsnicmp(instance, L"PCI\\", 4) != 0)
            continue;
        wchar_t name[256]{};
        if (!SetupDiGetDeviceRegistryPropertyW(devices, &device, SPDRP_DEVICEDESC, nullptr, reinterpret_cast<PBYTE>(name),
                sizeof(name) - sizeof(wchar_t), nullptr) ||
            !name[0] || cards.contains(name))
            continue;
        if (!cards.empty())
            cards += L", ";
        cards += name;
    }
    SetupDiDestroyDeviceInfoList(devices);
    return Narrow(cards);
}

void show_note(const pcstr title, const pcstr text)
{
    MessageBoxW(nullptr, Widen(text).c_str(), Widen(title).c_str(), MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
}
} // namespace Platform
