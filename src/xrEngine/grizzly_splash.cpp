// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "grizzly_splash.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

// (The splash opens before the engine's core: nothing here takes the engine's allocator or file system.)

namespace
{
struct GrizzlyStroke
{
    float x0, y0, x1, y1, start;
};
#include "grizzly_emblem.inl"

constexpr u32 stroke_count = u32(std::size(grizzly_strokes));

// The look, one formula for every pixel. Lengths are in the emblem's frame (1 = half the window's
// height): the tube's half-width and the glow's near and far falloffs with their weights; the tube's core is
// nearly white, its glow violet.
constexpr float half_width = 0.0072f;
constexpr float glow_near = 0.011f, glow_near_k = 0.60f;
constexpr float glow_far = 0.05f, glow_far_k = 0.24f;
constexpr float hot[3] = { 0.93f, 0.80f, 1.0f };
constexpr float neon[3] = { 0.55f, 0.16f, 1.0f };
constexpr float exposure = 1.5f;

// The second the last stroke has been traced.
float lit_at()
{
    float last = 0.f;
    for (const GrizzlyStroke& s : grizzly_strokes)
        last = std::max(last, s.start);
    return last + grizzly_stroke_seconds;
}

// The tube's brightness: full while it lights up, three dips as it catches, then a slow breath.
float brightness(float t, float lit)
{
    const float c = t - lit;
    if (c < 0.f)
        return 1.f;
    if (c < 0.45f)
    {
        constexpr float dips[][3] = { { 0.04f, 0.09f, 0.25f }, { 0.15f, 0.18f, 0.55f }, { 0.30f, 0.34f, 0.35f } };
        for (const auto& d : dips)
            if (c >= d[0] && c < d[1])
                return d[2];
        return 1.f;
    }
    return 0.95f + 0.05f * std::cos((c - 0.45f) * 1.6f);
}

// A pixel of the lit emblem: px, py in the emblem's frame, aa a pixel there.
void shade(float px, float py, float aa, u8 rgb[3])
{
    float d = 1e9f;
    for (const GrizzlyStroke& s : grizzly_strokes)
    {
        const float bx = s.x1 - s.x0, by = s.y1 - s.y0;
        const float ax = px - s.x0, ay = py - s.y0;
        const float h = std::clamp((ax * bx + ay * by) / std::max(bx * bx + by * by, 1e-8f), 0.f, 1.f);
        d = std::min(d, std::hypot(ax - bx * h, ay - by * h));
    }
    const float core = std::clamp((half_width + aa - d) / (2.f * aa), 0.f, 1.f);
    const float glow = glow_near_k * std::exp(-d / glow_near) + glow_far_k * std::exp(-d / glow_far);
    for (int i = 0; i < 3; ++i)
        rgb[i] = u8(std::clamp(1.f - std::exp(-(core * hot[i] + glow * neon[i]) * exposure), 0.f, 1.f) * 255.f + 0.5f);
}

// The finished frame on the CPU, every core on its own rows, into the window's surface.
void draw_cpu(SDL_Window* window)
{
    SDL_Surface* surface = SDL_GetWindowSurface(window);
    if (!surface || SDL_BYTESPERPIXEL(surface->format) != 4)
        return;
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    const int w = surface->w, h = surface->h;
    const float unit = float(h) * 0.5f;
    const u32 threads = std::clamp(std::thread::hardware_concurrency(), 1u, 16u);
    std::vector<std::thread> pool;
    for (u32 k = 0; k < threads; ++k)
    {
        pool.emplace_back([=]
        {
            for (int y = int(k); y < h; y += int(threads))
            {
                auto* row = reinterpret_cast<u32*>(static_cast<u8*>(surface->pixels) + y * surface->pitch);
                for (int x = 0; x < w; ++x)
                {
                    u8 rgb[3];
                    shade((float(x) + 0.5f - w * 0.5f) / unit, (h * 0.5f - float(y) - 0.5f) / unit, 1.f / unit, rgb);
                    row[x] = SDL_MapSurfaceRGB(surface, rgb[0], rgb[1], rgb[2]);
                }
            }
        });
    }
    for (std::thread& t : pool)
        t.join();
    if (SDL_MUSTLOCK(surface))
        SDL_UnlockSurface(surface);
    SDL_UpdateWindowSurface(window);
}

// The animated splash drawn on the CPU into a bitmap the window's device context takes (GDI): no graphics device, so it
// is the same whichever renderer the game starts next. A stroke grows from its first end over grizzly_stroke_seconds from
// its start, so the distance to the emblem only shrinks as it is traced: every frame brings the distance of the pixels
// near the strokes still growing up to date, and the tube's light of those pixels with it; the colours of the frame come
// from that light through a table made for the frame's brightness.
class SplashCanvas
{
    // Beyond this distance (the emblem's frame) the glow adds less than half a step of 8 bits.
    static constexpr float reach = 0.3f;
    // the tube's light per channel in steps of 1/scale, and the colour table over it
    static constexpr float scale = 512.f;
    static constexpr u32 levels = 2048;

    HWND m_window;
    HDC m_target{};
    HDC m_memory{};
    HBITMAP m_bitmap{};
    HGDIOBJ m_previous{};
    u32* m_pixels{};
    int m_width, m_height;
    float m_unit, m_aa;
    std::vector<float> m_distance;
    std::vector<u16> m_light; // three per pixel: red, green, blue
    bool m_done[stroke_count]{};
    u8 m_table[levels]{};

public:
    SplashCanvas(HWND window, int width, int height)
        : m_window(window), m_width(width), m_height(height), m_unit(float(height) * 0.5f), m_aa(1.f / m_unit),
          m_distance(size_t(width) * height, 1e9f), m_light(size_t(width) * height * 3, 0)
    {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = width;
        bi.bmiHeader.biHeight = -height;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        m_target = GetDC(window);
        m_memory = m_target ? CreateCompatibleDC(m_target) : nullptr;
        void* bits = nullptr;
        m_bitmap = m_memory ? CreateDIBSection(m_memory, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (m_bitmap)
        {
            m_previous = SelectObject(m_memory, m_bitmap);
            m_pixels = static_cast<u32*>(bits);
        }
    }

    ~SplashCanvas()
    {
        if (m_previous)
            SelectObject(m_memory, m_previous);
        if (m_bitmap)
            DeleteObject(m_bitmap);
        if (m_memory)
            DeleteDC(m_memory);
        if (m_target)
            ReleaseDC(m_window, m_target);
    }

    explicit operator bool() const { return m_pixels != nullptr; }

    // The strokes traced up to the second t.
    void trace(float t)
    {
        for (u32 i = 0; i < stroke_count; ++i)
        {
            if (m_done[i])
                continue;
            const GrizzlyStroke& s = grizzly_strokes[i];
            const float k = std::clamp((t - s.start) / grizzly_stroke_seconds, 0.f, 1.f);
            if (k <= 0.f)
                continue;
            add_segment(s.x0, s.y0, s.x0 + (s.x1 - s.x0) * k, s.y0 + (s.y1 - s.y0) * k);
            m_done[i] = k >= 1.f;
        }
    }

    // The frame at the brightness w, shown in the window.
    void show(float w)
    {
        for (u32 i = 0; i < levels; ++i)
            m_table[i] = u8(std::clamp(1.f - std::exp(-(float(i) / scale) * w), 0.f, 1.f) * 255.f + 0.5f);
        const size_t count = size_t(m_width) * m_height;
        const u16* light = m_light.data();
        for (size_t p = 0; p < count; ++p, light += 3)
            m_pixels[p] = 0xFF000000u | u32(m_table[light[0]]) << 16 | u32(m_table[light[1]]) << 8 | u32(m_table[light[2]]);
        GdiFlush();
        BitBlt(m_target, 0, 0, m_width, m_height, m_memory, 0, 0, SRCCOPY);
    }

    // -splash_capture (QA): the frame into splash_<ms>.bmp in the working folder.
    void capture(float t) const
    {
        char name[64];
        std::snprintf(name, sizeof(name), "splash_%05d.bmp", int(t * 1000.f));
        FILE* f = std::fopen(name, "wb");
        if (!f)
            return;
        const u32 row = u32(m_width) * 4, size = row * u32(m_height);
        BITMAPFILEHEADER fh{ 0x4D42, DWORD(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + size), 0, 0,
            DWORD(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)) };
        BITMAPINFOHEADER ih{ sizeof(BITMAPINFOHEADER), LONG(m_width), -LONG(m_height), 1, 32, BI_RGB, size };
        std::fwrite(&fh, sizeof(fh), 1, f);
        std::fwrite(&ih, sizeof(ih), 1, f);
        std::fwrite(m_pixels, size, 1, f);
        std::fclose(f);
    }

private:
    // The pixels within reach of the segment a-b take its distance where it is nearer, and their light.
    void add_segment(float ax, float ay, float bx, float by)
    {
        const float half_w = float(m_width) * 0.5f, half_h = float(m_height) * 0.5f;
        const int x0 = std::max(int(std::floor((std::min(ax, bx) - reach) * m_unit + half_w)), 0);
        const int x1 = std::min(int(std::ceil((std::max(ax, bx) + reach) * m_unit + half_w)), m_width);
        const int y0 = std::max(int(std::floor(half_h - (std::max(ay, by) + reach) * m_unit)), 0);
        const int y1 = std::min(int(std::ceil(half_h - (std::min(ay, by) - reach) * m_unit)), m_height);
        const float sx = bx - ax, sy = by - ay;
        const float inv = 1.f / std::max(sx * sx + sy * sy, 1e-8f);
        for (int y = y0; y < y1; ++y)
        {
            const float py = (half_h - float(y) - 0.5f) / m_unit;
            for (int x = x0; x < x1; ++x)
            {
                const float px = (float(x) + 0.5f - half_w) / m_unit;
                const float qx = px - ax, qy = py - ay;
                const float h = std::clamp((qx * sx + qy * sy) * inv, 0.f, 1.f);
                const float d = std::hypot(qx - sx * h, qy - sy * h);
                const size_t p = size_t(y) * m_width + x;
                if (d >= m_distance[p])
                    continue;
                m_distance[p] = d;
                const float core = std::clamp((half_width + m_aa - d) / (2.f * m_aa), 0.f, 1.f);
                const float glow = glow_near_k * std::exp(-d / glow_near) + glow_far_k * std::exp(-d / glow_far);
                for (int c = 0; c < 3; ++c)
                {
                    const float light = (core * hot[c] + glow * neon[c]) * exposure * scale + 0.5f;
                    m_light[p * 3 + c] = u16(std::min(light, float(levels - 1)));
                }
            }
        }
    }
};

// The animated splash; false where the window cannot be drawn into this way (the finished frame is drawn once then).
bool run_gdi(SDL_Window* window, const std::atomic_bool& should_exit)
{
    const auto hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd)
        return false;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int width = int(rc.right - rc.left), height = int(rc.bottom - rc.top);
    if (width <= 0 || height <= 0)
        return false;
    SplashCanvas canvas(hwnd, width, height);
    if (!canvas)
        return false;

    // A frame per composition of the desktop, as a swap chain presenting with a sync interval of one would.
    using DwmFlushFunction = HRESULT(WINAPI*)();
    const HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto dwm_flush = dwm ? reinterpret_cast<DwmFlushFunction>(GetProcAddress(dwm, "DwmFlush")) : nullptr;

    const float lit = lit_at();
    // (the command line straight from Windows: the engine has not parsed it yet)
    const bool captures = strstr(GetCommandLineA(), "-splash_capture") != nullptr;
    const float capture_at[] = { 0.45f, 0.9f, lit - 0.05f, lit + 0.1f, lit + 1.0f };
    u32 captured = 0;
    const auto started = std::chrono::steady_clock::now();
    while (!should_exit.load(std::memory_order_acquire))
    {
        const auto now = std::chrono::steady_clock::now();
        const float t = std::chrono::duration<float>(now - started).count();
        canvas.trace(t);
        canvas.show(brightness(t, lit));
        if (captures && captured < std::size(capture_at) && t >= capture_at[captured])
            canvas.capture(capture_at[captured++]);
        if (!dwm_flush || FAILED(dwm_flush()))
            std::this_thread::sleep_until(now + std::chrono::microseconds(16667));
        // (Once lit, a breath at a few frames a second is all it shows: the loading behind gets the machine.)
        if (t > lit + 0.6f)
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    if (dwm)
        FreeLibrary(dwm);
    return true;
}

// The window's size for the desktop it opens on: a share of the display's height, 16:10.
void splash_size(int& width, int& height)
{
    const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    const int screen_w = mode && mode->w > 0 ? mode->w : 1920;
    const int screen_h = mode && mode->h > 0 ? mode->h : 1080;
    // (about a quarter of the screen, as a launcher splash usually is: 390 x 624 at 1440p, 292 x 467 at 1080p)
    height = std::clamp(int(std::lround(screen_h * 0.27)), 240, screen_h);
    width = std::min(int(std::lround(height * 1.6)), int(screen_w * 0.9));
}

struct
{
    SDL_Window* window{};
    std::thread thread;
    std::atomic_bool over{};
} splash;

void run_splash()
{
    if (run_gdi(splash.window, splash.over))
        return;
    draw_cpu(splash.window);
    while (!splash.over.load(std::memory_order_acquire))
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
}
} // namespace

void grizzly_splash_show(const bool topmost)
{
    SDL_WindowFlags flags = SDL_WINDOW_BORDERLESS | SDL_WINDOW_HIDDEN;
    if (topmost)
        flags |= SDL_WINDOW_ALWAYS_ON_TOP;

    int width, height;
    splash_size(width, height);
    splash.window = SDL_CreateWindow("Grizzly", width, height, flags);
    if (!splash.window)
    {
        Msg("~ Couldn't create the splash window: %s", SDL_GetError());
        return;
    }
    SDL_SetWindowPosition(splash.window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_ShowWindow(splash.window);

    splash.over = false;
    splash.thread = Threading::RunThread("Splash Thread", &run_splash);
    SDL_PumpEvents();
}

void grizzly_splash_hide()
{
    if (!splash.window)
        return;
    splash.over.store(true, std::memory_order_release);
    splash.thread.join();
    SDL_DestroyWindow(splash.window);
    splash.window = nullptr;
}
