// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Layers/Vulkan/Platform/Surface.h"

#include "xrCore/xrCore.h"

#include <windows.h>

#include <tlhelp32.h>
#include <vulkan/vulkan_win32.h>

#include <algorithm>

namespace Platform
{
namespace
{
bool obs_is_running()
{
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE)
        return true;
    PROCESSENTRY32W process{ sizeof process };
    bool found = false;
    for (BOOL more = Process32FirstW(all, &process); more && !found; more = Process32NextW(all, &process))
        found = !_wcsicmp(process.szExeFile, L"obs64.exe") || !_wcsicmp(process.szExeFile, L"obs32.exe");
    CloseHandle(all);
    return found;
}
} // namespace

std::span<const pcstr> surface_extensions()
{
    static constexpr pcstr extensions[]{ VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME };
    return extensions;
}

void leave_idle_capture_out()
{
    // The layer's own switch; any value will do. This one tells the switch of the game that started this one from the player's.
    static constexpr pcstr leave_out = "DISABLE_VULKAN_OBS_CAPTURE", ours = "OBS is not running";
    char value[32]{};
    const DWORD length = GetEnvironmentVariableA(leave_out, value, DWORD(std::size(value)));
    if (length && xr_strcmp(value, ours))
        return;
    SetEnvironmentVariableA(leave_out, obs_is_running() ? nullptr : ours);
}

pcstr vulkan_library() { return "vulkan-1.dll"; }

pcstr surface_call() { return "vkCreateWin32SurfaceKHR"; }

VkResult make_surface(const VkInstance instance, const PFN_vkVoidFunction call, void* window, VkSurfaceKHR& surface)
{
    VkWin32SurfaceCreateInfoKHR info{ VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
    info.hinstance = GetModuleHandleW(nullptr);
    info.hwnd = static_cast<HWND>(window);
    return reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(call)(instance, &info, nullptr, &surface);
}

WindowSize window_size(void* window)
{
    RECT client{};
    GetClientRect(static_cast<HWND>(window), &client);
    return { u32(std::max(1L, client.right - client.left)), u32(std::max(1L, client.bottom - client.top)) };
}

void resize_window(void* window, const WindowSize size)
{
    const HWND hwnd = static_cast<HWND>(window);
    RECT client{};
    GetClientRect(hwnd, &client);
    if (client.right - client.left == LONG(size.width) && client.bottom - client.top == LONG(size.height))
        return;
    RECT rect{ 0, 0, LONG(size.width), LONG(size.height) };
    AdjustWindowRectEx(&rect, DWORD(GetWindowLongW(hwnd, GWL_STYLE)), FALSE, DWORD(GetWindowLongW(hwnd, GWL_EXSTYLE)));
    SetWindowPos(hwnd, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

bool window_minimized(void* window) { return IsIconic(static_cast<HWND>(window)); }

void answer_windows()
{
    MsgWaitForMultipleObjectsEx(0, nullptr, 1, QS_SENDMESSAGE, 0);
    MSG message;
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
}
} // namespace Platform
