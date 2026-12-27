// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Layers/Vulkan/Platform/LoadingWindow.h"

#include <windows.h>

#include <dwmapi.h>

#include <cstring>
#include <format>
#include <iterator>

namespace Platform
{
struct LoadingWindow::State
{
    HWND window{};
    bool cloaked{};
    RECT game{}, place{}; // where the game's client area is, and where the window was put

    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wp, LPARAM lp)
    {
        switch (message)
        {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_SETCURSOR: SetCursor(nullptr); return TRUE;
        case WM_ERASEBKGND: return 1;
        default: return DefWindowProcW(window, message, wp, lp);
        }
    }

    // A window that shows before its first frame would be black for a moment: it stays cloaked until it has one.
    void cloak(const bool on)
    {
        const BOOL value = on;
        cloaked = on;
        if (window)
            DwmSetWindowAttribute(window, DWMWA_CLOAK, &value, sizeof(value));
    }
};

LoadingWindow::LoadingWindow() : m_state(std::make_unique<State>()) {}
LoadingWindow::~LoadingWindow() = default;

bool LoadingWindow::make()
{
    WNDCLASSEXW type{ sizeof(type) };
    type.lpfnWndProc = State::procedure;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"GrizzlyLoadingScreenVulkan";
    type.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    RegisterClassExW(&type);
    // Not owned by the game's window: an owner on another thread would tie this thread's messages to that
    // one's, the very wait this window is there to avoid.
    m_state->window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, type.lpszClassName, L"", WS_POPUP, 0, 0, 16, 16, nullptr,
        nullptr, type.hInstance, nullptr);
    m_state->cloak(true);
    // Over the windows of this thread, whichever cursor is set there: a thread starts with the arrow.
    ShowCursor(FALSE);
    return m_state->window;
}

void LoadingWindow::destroy()
{
    if (m_state->window)
        DestroyWindow(m_state->window);
    m_state->window = nullptr;
}

WindowSize LoadingWindow::find_game(void* game)
{
    const HWND window = static_cast<HWND>(game);
    RECT client;
    POINT origin{ 0, 0 };
    if (!window || !GetClientRect(window, &client) || !ClientToScreen(window, &origin) || IsIconic(window) || !IsWindowVisible(window) ||
        client.right <= 0 || client.bottom <= 0)
        return {};
    m_state->game = { origin.x, origin.y, origin.x + client.right, origin.y + client.bottom };
    return { u32(client.right), u32(client.bottom) };
}

void LoadingWindow::cover_game(void* game)
{
    const HWND under = static_cast<HWND>(game), window = m_state->window;
    HWND above = GetWindow(under, GW_HWNDPREV);
    if (above == window && IsWindowVisible(window) && !std::memcmp(&m_state->game, &m_state->place, sizeof(RECT)))
        return;
    if (above == window)
        above = GetWindow(window, GW_HWNDPREV);
    if (!above || (GetWindowLongW(above, GWL_EXSTYLE) & WS_EX_TOPMOST))
        above = HWND_TOP;
    const RECT& to = m_state->game;
    SetWindowPos(window, above, to.left, to.top, to.right - to.left, to.bottom - to.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    m_state->place = to;
}

bool LoadingWindow::visible() const { return m_state->window && IsWindowVisible(m_state->window); }

void LoadingWindow::hide()
{
    if (!visible())
        return;
    ShowWindow(m_state->window, SW_HIDE);
    m_state->cloak(true);
}

bool LoadingWindow::show(const void* pixels, const WindowSize size)
{
    BITMAPINFO info{};
    info.bmiHeader = { sizeof(BITMAPINFOHEADER), LONG(size.width), -LONG(size.height), 1, 32, BI_RGB };
    const HDC dc = GetDC(m_state->window);
    if (!dc)
        return false;
    const bool shown = SetDIBitsToDevice(dc, 0, 0, size.width, size.height, 0, 0, 0, size.height, pixels, &info, DIB_RGB_COLORS) > 0;
    ReleaseDC(m_state->window, dc);
    if (shown && m_state->cloaked)
        m_state->cloak(false);
    return shown;
}

void LoadingWindow::answer()
{
    MSG message;
    while (PeekMessageW(&message, m_state->window, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

std::string LoadingWindow::cursor() const
{
    CURSORINFO info{ sizeof(info) };
    DWORD front = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &front);
    if (!visible() || m_state->cloaked || front != GetCurrentProcessId() || !GetCursorInfo(&info) || !(info.flags & CURSOR_SHOWING) ||
        !info.hCursor || !PtInRect(&m_state->place, info.ptScreenPos))
        return {};

    const HWND under = WindowFromPoint(info.ptScreenPos);
    char type[64]{};
    GetClassNameA(under, type, int(std::size(type)));
    DWORD process = 0;
    const DWORD thread = GetWindowThreadProcessId(under, &process);
    return std::format("{} at {},{}, over the window '{}' of {} thread {}{}", static_cast<const void*>(info.hCursor), info.ptScreenPos.x,
        info.ptScreenPos.y, type, process == front ? "the game's" : "another program's", thread,
        IsHungAppWindow(under) ? ", which answers nothing" : "");
}
} // namespace Platform
