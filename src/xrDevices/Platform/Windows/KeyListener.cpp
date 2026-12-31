// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "xrDevices/Platform/KeyListener.h"

#include "xrDevices/KeyTimes.h"

#include <SDL3/SDL_timer.h>

#include <windows.h>

namespace xray::devices
{
namespace
{
// Without a window the process hears nothing of the keyboard any more. The mouse, which the window's library listens to in
// the same way, is registered apart from it.
bool register_keyboard(const HWND window)
{
    constexpr USHORT GENERIC_DESKTOP = 1, KEYBOARD = 6;
    RAWINPUTDEVICE device{};
    device.usUsagePage = GENERIC_DESKTOP;
    device.usUsage = KEYBOARD;
    device.dwFlags = window ? 0 : RIDEV_REMOVE;
    device.hwndTarget = window;
    return RegisterRawInputDevices(&device, 1, sizeof(device)) != FALSE;
}

void note_key(const HRAWINPUT what, const u64 time, KeyTimes& times)
{
    RAWINPUT input;
    UINT size = sizeof(input);
    if (GetRawInputData(what, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) == UINT(-1) || input.header.dwType != RIM_TYPEKEYBOARD)
        return;

    // The numbers the messages of the window have: an extended key is told from the plain one by its upper byte.
    const RAWKEYBOARD& key = input.data.keyboard;
    if (key.MakeCode && !(key.Flags & RI_KEY_E1))
        times.note(u16(key.MakeCode | (key.Flags & RI_KEY_E0 ? 0xE000 : 0)), !(key.Flags & RI_KEY_BREAK), time);
}

void listen(const std::stop_token& stop, KeyTimes& times)
{
    // A window nobody sees: the messages of the devices need one.
    const HWND window = CreateWindowExW(0, L"Message", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    if (!window)
        return;
    if (register_keyboard(window))
    {
        Platform::set_thread_priority(Platform::ThreadPriority::time_critical);
        const std::stop_callback wake(stop, [thread = GetCurrentThreadId()] { PostThreadMessageW(thread, WM_NULL, 0, 0); });
        MSG message;
        while (!stop.stop_requested() && GetMessageW(&message, nullptr, 0, 0) > 0)
        {
            if (message.message == WM_INPUT)
                note_key(reinterpret_cast<HRAWINPUT>(message.lParam), SDL_GetTicksNS(), times);
            DispatchMessageW(&message);
        }
        register_keyboard(nullptr);
    }
    DestroyWindow(window);
}
} // namespace

Threading::OwnThread listen_to_keys(KeyTimes& times)
{
    return Threading::OwnThread("Key times", [&times](const std::stop_token& stop) { listen(stop, times); });
}
} // namespace xray::devices
