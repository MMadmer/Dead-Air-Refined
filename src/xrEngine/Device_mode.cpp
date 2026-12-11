#include "stdafx.h"

#include "xrCore/xr_token.h"
#include "xr_input.h"

xr_vector<xr_token> vid_monitor_token;
xr_map<u32, xr_vector<xr_token>> vid_mode_token;

void FillResolutionsForMonitor(const int monitorID)
{
    const int modeCount = SDL_GetNumDisplayModes(monitorID);
    R_ASSERT3(modeCount > 0, "Failed to find display modes", SDL_GetError());

    for (int i = modeCount - 1; i >= 0; --i)
    {
        SDL_DisplayMode mode;
        const int result = SDL_GetDisplayMode(monitorID, i, &mode);
        R_ASSERT3(result == 0, "Failed to find specified display mode", SDL_GetError());

        string256 buf;
        xr_sprintf(buf, sizeof(buf), "%ux%u (%dHz)", mode.w, mode.h, mode.refresh_rate);
        vid_mode_token[monitorID].emplace_back(xr_strdup(buf), i);
    }

    vid_mode_token[monitorID].emplace_back(nullptr, -1);
}

void FillImGuiMonitorData(const int monitorID)
{
    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();

    // Warning: the validity of monitor DPI information on Windows
    // depends on the application DPI awareness settings,
    // which generally needs to be set in the manifest or at runtime.
    ImGuiPlatformMonitor monitor;
    SDL_Rect r;
    SDL_GetDisplayBounds(monitorID, &r);
    monitor.MainPos = monitor.WorkPos = ImVec2((float)r.x, (float)r.y);
    monitor.MainSize = monitor.WorkSize = ImVec2((float)r.w, (float)r.h);

    SDL_GetDisplayUsableBounds(monitorID, &r);
    monitor.WorkPos = ImVec2((float)r.x, (float)r.y);
    monitor.WorkSize = ImVec2((float)r.w, (float)r.h);

    // FIXME-VIEWPORT: On MacOS SDL reports actual monitor DPI scale, ignoring OS configuration. We may want to set
    //  DpiScale to cocoa_window.backingScaleFactor here.
    float dpi = 0.0f;
    if (!SDL_GetDisplayDPI(monitorID, &dpi, nullptr, nullptr))
        monitor.DpiScale = dpi / 96.0f;

    monitor.PlatformHandle = (void*)(intptr_t)monitorID;
    platform_io.Monitors.push_back(monitor);
}

void CRenderDevice::FillVideoModes()
{
    ZoneScoped;

    if (!vid_monitor_token.empty())
        return;

    const int displayCount = SDL_GetNumVideoDisplays();
    R_ASSERT3(displayCount > 0, "Failed to find display", SDL_GetError());

    for (int i = 0; i < displayCount; ++i)
    {
        string256 buf;
        xr_sprintf(buf, "%d. %s", i, SDL_GetDisplayName(i));
        vid_monitor_token.emplace_back(xr_strdup(buf), i);

        FillResolutionsForMonitor(i);
        FillImGuiMonitorData(i);
    }
    vid_monitor_token.emplace_back(nullptr, -1);
}

void CRenderDevice::CleanupVideoModes()
{
    ZoneScoped;

    for (auto& [monitor_id, tokens] : vid_mode_token)
    {
        for (auto& token : tokens)
        {
            auto tokenName = const_cast<pstr>(token.name);
            xr_free(tokenName);
        }
        tokens.clear();
    }
    vid_mode_token.clear();

    for (auto& token : vid_monitor_token)
    {
        pstr tokenName = const_cast<pstr>(token.name);
        xr_free(tokenName);
    }
    vid_monitor_token.clear();

    ImGui::GetPlatformIO().Monitors.resize(0);
}

void CRenderDevice::SetWindowDraggable(bool draggable)
{
    // Only draggable if resizable too
    const bool windowed = psDeviceMode.WindowStyle == rsWindowed || psDeviceMode.WindowStyle == rsWindowedBorderless;
    const bool resizable = SDL_GetWindowFlags(Device.m_sdlWnd) & SDL_WINDOW_RESIZABLE;
    m_allowWindowDrag = draggable && windowed && resizable;

    SDL_SetWindowOpacity(Device.m_sdlWnd, m_allowWindowDrag ? 0.95f : 1.0f);
}

void CRenderDevice::UpdateWindowProps()
{
    ZoneScoped;

    const bool windowed = psDeviceMode.WindowStyle != rsFullscreen;
    SelectResolution(windowed);

    // Changing monitor, unset fullscreen for the previous monitor
    // and move the window to the new monitor
    if (SDL_GetWindowDisplayIndex(m_sdlWnd) != static_cast<int>(psDeviceMode.Monitor))
    {
        SDL_SetWindowFullscreen(m_sdlWnd, SDL_DISABLE);

        SDL_Rect rect;
        SDL_GetDisplayBounds(psDeviceMode.Monitor, &rect);
        SDL_SetWindowPosition(m_sdlWnd, rect.x, rect.y);
    }

    if (psDeviceMode.WindowStyle == rsFullscreenBorderless)
    {
        SDL_DisplayMode current;
        SDL_GetCurrentDisplayMode(psDeviceMode.Monitor, &current);

        SDL_SetWindowFullscreen(m_sdlWnd, SDL_DISABLE);
        SDL_SetWindowBordered(m_sdlWnd, SDL_FALSE);
        SDL_SetWindowResizable(m_sdlWnd, SDL_FALSE);
        SDL_SetWindowSize(m_sdlWnd, current.w, current.h);
        SDL_SetWindowFullscreen(m_sdlWnd, SDL_WINDOW_FULLSCREEN_DESKTOP);
    }
    else if (windowed)
    {
        const bool drawBorders = psDeviceMode.WindowStyle == rsWindowed;

        SDL_SetWindowFullscreen(m_sdlWnd, SDL_DISABLE);
        SDL_SetWindowBordered(m_sdlWnd, drawBorders ? SDL_TRUE : SDL_FALSE);
        SDL_SetWindowResizable(m_sdlWnd, SDL_TRUE);
        SDL_SetWindowSize(m_sdlWnd, psDeviceMode.Width, psDeviceMode.Height);

        if (drawBorders)
            SDL_SetWindowPosition(m_sdlWnd, SDL_WINDOWPOS_CENTERED_DISPLAY(psDeviceMode.Monitor),
                SDL_WINDOWPOS_CENTERED_DISPLAY(psDeviceMode.Monitor));
    }
    else
    {
        // Leaving and re-entering SDL's exclusive fullscreen restores the desktop display mode in
        // between, which pulls the output out from under the swap chain: DXGI drops exclusive
        // ownership and with it the vblank pacing of Present. UpdateWindowProps runs on every
        // reset and on startup, so pay that price only when the requested mode is not applied yet.
        SDL_DisplayMode mode;
        SDL_GetWindowDisplayMode(m_sdlWnd, &mode);

        const Uint32 windowFlags = SDL_GetWindowFlags(m_sdlWnd);
        const bool exclusiveAlready = (windowFlags & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN;
        const bool modeApplied = mode.w == static_cast<int>(psDeviceMode.Width) &&
            mode.h == static_cast<int>(psDeviceMode.Height) &&
            mode.refresh_rate == static_cast<int>(psDeviceMode.RefreshRate);

        if (!exclusiveAlready || !modeApplied)
        {
            SDL_SetWindowFullscreen(m_sdlWnd, SDL_DISABLE);
            SDL_SetWindowResizable(m_sdlWnd, SDL_FALSE);
            SDL_SetWindowBordered(m_sdlWnd, SDL_FALSE);
            SDL_SetWindowSize(m_sdlWnd, psDeviceMode.Width, psDeviceMode.Height);

            mode.w = psDeviceMode.Width;
            mode.h = psDeviceMode.Height;
            mode.refresh_rate = psDeviceMode.RefreshRate;
            SDL_SetWindowDisplayMode(m_sdlWnd, &mode);
            SDL_SetWindowFullscreen(m_sdlWnd, SDL_WINDOW_FULLSCREEN);
            // DXGI grants exclusive ownership of the output to the foreground window only; a
            // window that lost the foreground during the mode switch would be refused it.
            SDL_RaiseWindow(m_sdlWnd);
        }
    }

    SDL_PumpEvents();
    UpdateWindowRects();

    ImGuiIO& io = ImGui::GetIO();

    io.DisplaySize = { static_cast<float>(psDeviceMode.Width), static_cast<float>(psDeviceMode.Height) };
    io.DisplayFramebufferScale = ImVec2{ float(dwWidth / m_rcWindowClient.w), float(dwHeight / m_rcWindowClient.h) };
}

void CRenderDevice::UpdateWindowRects()
{
    m_rcWindowClient.x = 0;
    m_rcWindowClient.y = 0;
    SDL_GetWindowSize(m_sdlWnd, &m_rcWindowClient.w, &m_rcWindowClient.h);

    SDL_GetWindowPosition(m_sdlWnd, &m_rcWindowBounds.x, &m_rcWindowBounds.y);
    SDL_GetWindowSize(m_sdlWnd, &m_rcWindowBounds.w, &m_rcWindowBounds.h);

    int top, left, bottom, right;
    SDL_GetWindowBordersSize(m_sdlWnd, &top, &left, &bottom, &right);
    m_rcWindowBounds.x -= left;
    m_rcWindowBounds.y -= top;
    m_rcWindowBounds.w += right;
    m_rcWindowBounds.h += bottom;
}

void CRenderDevice::SelectResolution(const bool windowed)
{
    // Dedicated server hardcoded resolution
    // XXX: to be removed
    if (GEnv.isDedicatedServer)
    {
        psDeviceMode.Width = 640;
        psDeviceMode.Height = 480;
    }
    else if (psDeviceMode.Width == 0 && psDeviceMode.Height == 0 && psDeviceMode.RefreshRate == 0)
    {
        SDL_DisplayMode current;
        SDL_GetCurrentDisplayMode(psDeviceMode.Monitor, &current);
        psDeviceMode.Width = current.w;
        psDeviceMode.Height = current.h;
        psDeviceMode.RefreshRate = current.refresh_rate;
    }
    else if (!windowed) // check if safe for fullscreen
    {
        SDL_DisplayMode requested =
        {
            SDL_PIXELFORMAT_UNKNOWN,
            static_cast<int>(psDeviceMode.Width),
            static_cast<int>(psDeviceMode.Height),
            static_cast<int>(psDeviceMode.RefreshRate),
            nullptr
        };

        SDL_DisplayMode closest;
        if (!SDL_GetClosestDisplayMode(psDeviceMode.Monitor, &requested, &closest))
        {
            SDL_GetCurrentDisplayMode(psDeviceMode.Monitor, &closest);
        }

        psDeviceMode.Width = closest.w;
        psDeviceMode.Height = closest.h;
        psDeviceMode.RefreshRate = closest.refresh_rate;
    }

    // The render size belongs to the renderer (an upscaler shrinks it at every reset); only a new
    // display size brings it back to the display until the renderer picks again. Reset() calls
    // this once more after the renderer reset, which used to undo the upscaler's size.
    if (dwWidth != u32(psDeviceMode.Width) || dwHeight != u32(psDeviceMode.Height) || !dwRenderWidth || !dwRenderHeight)
    {
        dwRenderWidth = psDeviceMode.Width;
        dwRenderHeight = psDeviceMode.Height;
    }
    dwWidth = psDeviceMode.Width;
    dwHeight = psDeviceMode.Height;
}

SDL_Window* CRenderDevice::GetApplicationWindow()
{
    return m_sdlWnd;
}

namespace
{
// A window answers its own thread: from another one each SDL call that changes it sends it a message and waits for the
// answer, and the window's thread may be waiting for the very thread that failed (a renderer's thread that crashed).
// From there the window is only asked to go, with no wait.
bool on_window_thread(void* hwnd)
{
#ifdef XR_PLATFORM_WINDOWS
    return !hwnd || GetWindowThreadProcessId(static_cast<HWND>(hwnd), nullptr) == GetCurrentThreadId();
#else
    return true;
#endif
}
} // namespace

void CRenderDevice::OnErrorDialog(bool beforeDialog)
{
    if (!on_window_thread(GetApplicationWindowHandle()))
    {
#ifdef XR_PLATFORM_WINDOWS
        // Out of the dialog's way, and back once it is answered (an assert ignored, the game goes on).
        if (beforeDialog)
            ClipCursor(nullptr);
        ShowWindowAsync(static_cast<HWND>(GetApplicationWindowHandle()), beforeDialog ? SW_MINIMIZE : SW_RESTORE);
#endif
        return;
    }
    const bool restore = !beforeDialog;
    const bool needUpdateInput = pInput && pInput->IsExclusiveMode();

    if (restore)
        UpdateWindowProps();
    else
        SDL_SetWindowFullscreen(m_sdlWnd, SDL_FALSE);

    if (needUpdateInput)
        pInput->GrabInput(restore);
}

void CRenderDevice::OnFatalError()
{
    if (!on_window_thread(GetApplicationWindowHandle()))
    {
#ifdef XR_PLATFORM_WINDOWS
        ShowWindowAsync(static_cast<HWND>(GetApplicationWindowHandle()), SW_HIDE);
#endif
        return;
    }
    // make it sure window will hide in any way
    SDL_SetWindowFullscreen(m_sdlWnd, SDL_FALSE);
    SDL_SetWindowAlwaysOnTop(m_sdlWnd, SDL_FALSE);
    SDL_ShowWindow(m_sdlWnd);
    SDL_MinimizeWindow(m_sdlWnd);
    SDL_HideWindow(m_sdlWnd);
}
