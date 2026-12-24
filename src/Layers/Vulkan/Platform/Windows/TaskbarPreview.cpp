// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Layers/Vulkan/Platform/TaskbarPreview.h"

#include <windows.h>

#include <dwmapi.h>

#include <algorithm>

namespace Platform
{
namespace
{
BITMAPINFO rows_from_the_top(const u32 width, const u32 height)
{
    BITMAPINFO info{};
    info.bmiHeader = { sizeof(BITMAPINFOHEADER), LONG(width), -LONG(height), 1, 32, BI_RGB };
    return info;
}
} // namespace

struct TaskbarPreview::State
{
    static constexpr u64 kLooks = 250; // milliseconds a request counts for

    HWND window{};
    WNDPROC before{};
    void (*heard)(u32 message){};
    bool enabled{};
    HBITMAP bitmap{};
    void* pixels{};
    WindowSize size;
    u64 wanted_until{};

    static inline State* s_listening{};

    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wp, LPARAM lp)
    {
        if (!s_listening || s_listening->window != window)
            return DefWindowProc(window, message, wp, lp);
        s_listening->heard(message);
        if (s_listening->answer(message, lp))
            return 0;
        return CallWindowProc(s_listening->before, window, message, wp, lp);
    }

    bool answer(const UINT message, const LPARAM lp)
    {
        if (!enabled || (message != WM_DWMSENDICONICTHUMBNAIL && message != WM_DWMSENDICONICLIVEPREVIEWBITMAP))
            return false;
        wanted_until = GetTickCount64() + kLooks;
        if (!bitmap)
            return false;
        if (message == WM_DWMSENDICONICTHUMBNAIL)
        {
            const HBITMAP small_picture = scaled(HIWORD(lp), LOWORD(lp));
            const bool shown = small_picture && DwmSetIconicThumbnail(window, small_picture, 0) >= 0;
            DeleteObject(small_picture);
            return shown;
        }
        const WindowSize client = window_size(window);
        const HBITMAP fitted = size.width > client.width || size.height > client.height ? scaled(client.width, client.height) : bitmap;
        const bool shown = fitted && DwmSetIconicLivePreviewBitmap(window, fitted, nullptr, DWM_SIT_DISPLAYFRAME) >= 0;
        if (fitted != bitmap)
            DeleteObject(fitted);
        return shown;
    }

    // The picture in that much room, its proportions kept.
    HBITMAP scaled(const u32 most_width, const u32 most_height) const
    {
        if (!pixels || !most_width || !most_height)
            return nullptr;
        u32 width = most_width, height = u32(u64(size.height) * most_width / size.width);
        if (height > most_height)
        {
            height = most_height;
            width = u32(u64(size.width) * most_height / size.height);
        }
        width = std::max(width, 1u);
        height = std::max(height, 1u);

        const BITMAPINFO to = rows_from_the_top(width, height), from = rows_from_the_top(size.width, size.height);
        void* bits{};
        const HBITMAP made = CreateDIBSection(nullptr, &to, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!made)
            return nullptr;
        const HDC dc = CreateCompatibleDC(nullptr);
        const HGDIOBJ held = SelectObject(dc, made);
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        const int copied = StretchDIBits(dc, 0, 0, int(width), int(height), 0, 0, int(size.width), int(size.height), pixels, &from,
            DIB_RGB_COLORS, SRCCOPY);
        SelectObject(dc, held);
        DeleteDC(dc);
        if (copied != int(GDI_ERROR))
            return made;
        DeleteObject(made);
        return nullptr;
    }
};

TaskbarPreview::TaskbarPreview() : m_state(std::make_unique<State>()) {}
TaskbarPreview::~TaskbarPreview() { detach(); }

void TaskbarPreview::attach(void* window, void (*heard)(u32 message))
{
    if (State::s_listening)
        return;
    const HWND hwnd = static_cast<HWND>(window);
    m_state->window = hwnd;
    m_state->heard = heard;
    m_state->before = reinterpret_cast<WNDPROC>(GetWindowLongPtr(hwnd, GWLP_WNDPROC));
    State::s_listening = m_state.get();
    SetWindowLongPtr(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&State::procedure));
}

void TaskbarPreview::detach()
{
    if (State::s_listening != m_state.get())
        return;
    enable(false);
    SetWindowLongPtr(m_state->window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(m_state->before));
    State::s_listening = nullptr;
    m_state->window = nullptr;
}

bool TaskbarPreview::minimized() const { return m_state->window && IsIconic(m_state->window); }

void TaskbarPreview::enable(const bool on)
{
    if (m_state->enabled == on || !m_state->window)
        return;
    m_state->enabled = on;
    // The system asks for pictures only while the window says it has them.
    const BOOL value = on;
    DwmSetWindowAttribute(m_state->window, DWMWA_FORCE_ICONIC_REPRESENTATION, &value, sizeof(value));
    DwmSetWindowAttribute(m_state->window, DWMWA_HAS_ICONIC_BITMAP, &value, sizeof(value));
    if (!on)
        return drop_picture();
    m_state->wanted_until = GetTickCount64() + State::kLooks;
    show();
}

bool TaskbarPreview::wanted() const { return m_state->enabled && GetTickCount64() <= m_state->wanted_until; }

u32* TaskbarPreview::picture(const WindowSize size)
{
    if (!m_state->bitmap || m_state->size.width != size.width || m_state->size.height != size.height)
    {
        drop_picture();
        const BITMAPINFO info = rows_from_the_top(size.width, size.height);
        m_state->bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &m_state->pixels, nullptr, 0);
        m_state->size = size;
    }
    return m_state->bitmap ? static_cast<u32*>(m_state->pixels) : nullptr;
}

void TaskbarPreview::drop_picture()
{
    if (m_state->bitmap)
        DeleteObject(m_state->bitmap);
    m_state->bitmap = nullptr;
    m_state->pixels = nullptr;
}

void TaskbarPreview::show() { DwmInvalidateIconicBitmaps(m_state->window); }
} // namespace Platform
