#include "stdafx.h"

#include "xrCore/xr_token.h"
#include "xr_input.h"

xr_vector<xr_token> vid_monitor_token;
xr_map<u32, xr_vector<xr_token>> vid_mode_token;

namespace
{
// The rate as Windows, the menu and user.ltx write it: whole, a television's (59.94, 119.88) rounded down, which keeps
// it apart from the plain one beside it.
u32 WholeRate(const float rate)
{
    const float whole = std::round(rate);
    const bool television = rate < whole && std::abs(rate * 1.001f - whole) < 0.01f;
    return static_cast<u32>(television ? whole - 1.f : whole);
}

const SDL_DisplayMode& CurrentModeOf(const u32 monitor)
{
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(CRenderDevice::DisplayOfMonitor(monitor));
    R_ASSERT3(mode, "Failed to read the display mode", SDL_GetError());
    return *mode;
}

// The mode of the display that is the closest to the one the settings ask for. A rate the display lacks gives the next
// faster one: SDL alone answers 60 Hz with 40 on a display that has 40 and 165.
bool ClosestMode(SDL_DisplayMode& mode)
{
    const SDL_DisplayID display = CRenderDevice::DisplayOfMonitor(psDeviceMode.Monitor);
    const float rate = static_cast<float>(psDeviceMode.RefreshRate);
    if (!SDL_GetClosestFullscreenDisplayMode(display, static_cast<int>(psDeviceMode.Width),
            static_cast<int>(psDeviceMode.Height), rate, false, &mode))
        return false;
    if (mode.refresh_rate > rate - 1.f)
        return true;

    // Sorted from the highest rate of a size to its lowest.
    int count = 0;
    SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(display, &count);
    for (int i = count - 1; i >= 0; --i)
    {
        if (modes[i]->w == mode.w && modes[i]->h == mode.h && modes[i]->refresh_rate > rate)
        {
            mode = *modes[i];
            break;
        }
    }
    SDL_free(modes);
    return true;
}
} // namespace

u32 CRenderDevice::MonitorCount()
{
    int count = 0;
    SDL_free(SDL_GetDisplays(&count));
    return static_cast<u32>(count);
}

u32 CRenderDevice::MonitorOfDisplay(const SDL_DisplayID display)
{
    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&count);
    const auto it = std::find(displays, displays + count, display);
    const u32 monitor = it != displays + count ? static_cast<u32>(it - displays) : 0;
    SDL_free(displays);
    return monitor;
}

SDL_DisplayID CRenderDevice::DisplayOfMonitor(const u32 monitor)
{
    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&count);
    const SDL_DisplayID display = monitor < static_cast<u32>(count) ? displays[monitor] : SDL_GetPrimaryDisplay();
    SDL_free(displays);
    return display;
}

void FillResolutionsForMonitor(const u32 monitor)
{
    int modeCount = 0;
    SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(CRenderDevice::DisplayOfMonitor(monitor), &modeCount);
    R_ASSERT3(modeCount > 0, "Failed to find display modes", SDL_GetError());

    auto& tokens = vid_mode_token[monitor];
    for (int i = modeCount - 1; i >= 0; --i)
    {
        string256 buf;
        xr_sprintf(buf, "%dx%d (%uHz)", modes[i]->w, modes[i]->h, WholeRate(modes[i]->refresh_rate));
        if (tokens.empty() || xr_strcmp(tokens.back().name, buf) != 0)
            tokens.emplace_back(xr_strdup(buf), i);
    }
    SDL_free(modes);

    tokens.emplace_back(nullptr, -1);
}

void FillImGuiMonitorData(const u32 monitorID)
{
    const SDL_DisplayID display = CRenderDevice::DisplayOfMonitor(monitorID);
    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();

    // Warning: the validity of monitor DPI information on Windows
    // depends on the application DPI awareness settings,
    // which generally needs to be set in the manifest or at runtime.
    ImGuiPlatformMonitor monitor;
    SDL_Rect r;
    SDL_GetDisplayBounds(display, &r);
    monitor.MainPos = monitor.WorkPos = ImVec2((float)r.x, (float)r.y);
    monitor.MainSize = monitor.WorkSize = ImVec2((float)r.w, (float)r.h);

    SDL_GetDisplayUsableBounds(display, &r);
    monitor.WorkPos = ImVec2((float)r.x, (float)r.y);
    monitor.WorkSize = ImVec2((float)r.w, (float)r.h);

    if (const float scale = SDL_GetDisplayContentScale(display); scale > 0.f)
        monitor.DpiScale = scale;

    monitor.PlatformHandle = (void*)(intptr_t)monitorID;
    platform_io.Monitors.push_back(monitor);
}

void CRenderDevice::FillVideoModes()
{
    ZoneScoped;

    if (!vid_monitor_token.empty())
        return;

    const u32 displayCount = MonitorCount();
    R_ASSERT3(displayCount > 0, "Failed to find display", SDL_GetError());

    for (u32 i = 0; i < displayCount; ++i)
    {
        string256 buf;
        xr_sprintf(buf, "%u. %s", i, SDL_GetDisplayName(DisplayOfMonitor(i)));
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
    const SDL_DisplayID display = DisplayOfMonitor(psDeviceMode.Monitor);
    if (SDL_GetDisplayForWindow(m_sdlWnd) != display)
    {
        SDL_SetWindowFullscreen(m_sdlWnd, false);

        SDL_Rect rect;
        SDL_GetDisplayBounds(display, &rect);
        SDL_SetWindowPosition(m_sdlWnd, rect.x, rect.y);
        SDL_SyncWindow(m_sdlWnd);
    }

    // A fullscreen window with a mode of its own is an exclusive one, without it the desktop's size.
    const bool fullscreen = SDL_GetWindowFlags(m_sdlWnd) & SDL_WINDOW_FULLSCREEN;
    const SDL_DisplayMode* exclusive = fullscreen ? SDL_GetWindowFullscreenMode(m_sdlWnd) : nullptr;

    if (psDeviceMode.WindowStyle == rsFullscreenBorderless)
    {
        if (!fullscreen || exclusive)
        {
            SDL_SetWindowFullscreen(m_sdlWnd, false);
            SDL_SyncWindow(m_sdlWnd);
            SDL_SetWindowBordered(m_sdlWnd, false);
            SDL_SetWindowResizable(m_sdlWnd, false);
            const SDL_DisplayMode& current = CurrentModeOf(psDeviceMode.Monitor);
            SDL_SetWindowSize(m_sdlWnd, current.w, current.h);
            SDL_SetWindowFullscreenMode(m_sdlWnd, nullptr);
            SDL_SetWindowFullscreen(m_sdlWnd, true);
        }
    }
    else if (windowed)
    {
        const bool drawBorders = psDeviceMode.WindowStyle == rsWindowed;

        SDL_SetWindowFullscreen(m_sdlWnd, false);
        SDL_SyncWindow(m_sdlWnd);
        SDL_SetWindowBordered(m_sdlWnd, drawBorders);
        SDL_SetWindowResizable(m_sdlWnd, true);
        SDL_SetWindowSize(m_sdlWnd, psDeviceMode.Width, psDeviceMode.Height);

        if (drawBorders)
            SDL_SetWindowPosition(m_sdlWnd, SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    }
    else
    {
        // Leaving and re-entering SDL's exclusive fullscreen restores the desktop display mode in
        // between, which pulls the output out from under the swap chain: it drops exclusive
        // ownership and with it the vblank pacing of Present. UpdateWindowProps runs on every
        // reset and on startup, so pay that price only when the requested mode is not applied yet.
        SDL_DisplayMode mode;
        const bool found = ClosestMode(mode);
        const bool modeApplied = exclusive && found && exclusive->w == mode.w && exclusive->h == mode.h &&
            exclusive->refresh_rate == mode.refresh_rate;

        if (!modeApplied)
        {
            SDL_SetWindowFullscreen(m_sdlWnd, false);
            SDL_SyncWindow(m_sdlWnd);
            SDL_SetWindowResizable(m_sdlWnd, false);
            SDL_SetWindowBordered(m_sdlWnd, false);
            SDL_SetWindowSize(m_sdlWnd, psDeviceMode.Width, psDeviceMode.Height);
            SDL_SetWindowFullscreenMode(m_sdlWnd, found ? &mode : nullptr);
            SDL_SetWindowFullscreen(m_sdlWnd, true);
            // Exclusive ownership of the output goes to the foreground window only; a
            // window that lost the foreground during the mode switch would be refused it.
            SDL_RaiseWindow(m_sdlWnd);
        }
    }

    SDL_SyncWindow(m_sdlWnd);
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
        const SDL_DisplayMode& current = CurrentModeOf(psDeviceMode.Monitor);
        psDeviceMode.Width = current.w;
        psDeviceMode.Height = current.h;
        psDeviceMode.RefreshRate = WholeRate(current.refresh_rate);
    }
    else if (!windowed) // check if safe for fullscreen
    {
        SDL_DisplayMode closest;
        if (!ClosestMode(closest))
            closest = CurrentModeOf(psDeviceMode.Monitor);

        psDeviceMode.Width = closest.w;
        psDeviceMode.Height = closest.h;
        psDeviceMode.RefreshRate = WholeRate(closest.refresh_rate);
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
        SDL_SetWindowFullscreen(m_sdlWnd, false);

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
    SDL_SetWindowFullscreen(m_sdlWnd, false);
    SDL_SetWindowAlwaysOnTop(m_sdlWnd, false);
    SDL_ShowWindow(m_sdlWnd);
    SDL_MinimizeWindow(m_sdlWnd);
    SDL_HideWindow(m_sdlWnd);
}
