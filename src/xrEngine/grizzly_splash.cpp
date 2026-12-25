// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "grizzly_splash.h"
#include "grizzly_splash_picture.h"

#include "xrCore/Platform/Library.h"
#include "xrCore/Platform/Program.h"
#include "xrCore/Threading/OwnThread.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

namespace
{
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

// The picture in the window's surface: it needs no graphics device.
class SplashCanvas
{
    SDL_Window* m_window;
    SplashPicture m_picture;
    SDL_Surface* m_surface; // over its pixels

public:
    SplashCanvas(SDL_Window* window, int width, int height)
        : m_window(window), m_picture(width, height),
          m_surface(SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_XRGB8888, m_picture.pixels(), width * 4))
    {
    }

    ~SplashCanvas()
    {
        SDL_DestroySurface(m_surface);
        SDL_DestroyWindowSurface(m_window);
    }

    // The frame of the second t at the brightness w, shown in the window.
    void show(float t, float w)
    {
        m_picture.trace(t);
        m_picture.colour(w);
        if (SDL_Surface* const surface = SDL_GetWindowSurface(m_window))
        {
            SDL_BlitSurface(m_surface, nullptr, surface, nullptr);
            SDL_UpdateWindowSurface(m_window);
        }
    }

    // -splash_capture (QA): the frame into splash_<ms>.bmp in the working folder.
    void capture(float t) const
    {
        char name[64];
        std::snprintf(name, sizeof(name), "splash_%05d.bmp", int(t * 1000.f));
        SDL_SaveBMP(m_surface, name);
    }
};

void run_splash(SDL_Window* window, const std::atomic_bool& should_exit)
{
    int width = 0, height = 0;
    if (!SDL_GetWindowSizeInPixels(window, &width, &height) || width <= 0 || height <= 0)
        return;
    const auto canvas = std::make_unique<SplashCanvas>(window, width, height);

    // A frame per composition of the desktop, as a swap chain presenting with a sync interval of one would.
    const Platform::Library dwm("dwmapi.dll");
    const auto dwm_flush = dwm.find<long (*)()>("DwmFlush");

    const float lit = SplashPicture::lit_at();
    // (The line as the system keeps it: the engine has not read it yet.)
    const bool captures = Platform::command_line().contains(std::filesystem::path("-splash_capture").native());
    const float capture_at[] = { 0.45f, 0.9f, lit - 0.05f, lit + 0.1f, lit + 1.0f };
    u32 captured = 0;
    const auto started = std::chrono::steady_clock::now();
    while (!should_exit.load(std::memory_order_acquire))
    {
        const auto now = std::chrono::steady_clock::now();
        const float t = std::chrono::duration<float>(now - started).count();
        canvas->show(t, brightness(t, lit));
        if (captures && captured < std::size(capture_at) && t >= capture_at[captured])
            canvas->capture(capture_at[captured++]);
        if (!dwm_flush || dwm_flush() < 0)
            std::this_thread::sleep_until(now + std::chrono::microseconds(16667));
        // (Once lit, a breath at a few frames a second is all it shows: the loading behind gets the machine.)
        if (t > lit + 0.6f)
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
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
    Threading::OwnThread thread;
    std::atomic_bool over{};
} splash;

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
    splash.thread = Threading::RunThread("Splash Thread", [] { run_splash(splash.window, splash.over); });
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
