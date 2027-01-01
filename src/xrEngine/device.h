#pragma once
#ifndef xr_device
#define xr_device

// Note:
// ZNear - always 0.0f
// ZFar  - always 1.0f

#include "pure.h"

#include "xrCore/FrameClock.h"
#include "xrCore/FTimer.h"
#include "Stats.h"
#include "xrCommon/xr_list.h"
#include "xrCore/Delegate.h"

#define DEVICE_RESET_PRECACHE_FRAME_COUNT 10

#include "editor_base.h"
#include "Frame/SpareTime.h"
#include "Include/xrAPI/xrAPI.h"
#include "Include/xrRender/FactoryPtr.h"
#include "PictureSettings.h"
#include "Render.h"

#include "xrScriptEngine/ScriptExporter.hpp"

#include <SDL3/SDL.h>

// refs
class Task;

constexpr float VIEWPORT_NEAR = 0.05f;
constexpr float HUD_VIEWPORT_NEAR = 0.005f;

class CRenderDevice : public IWindowHandler,
                      public FrameTimes
{
public:
    // Main objects used for creating and rendering the 3D scene
    // Real application window resolution
    SDL_Rect m_rcWindowBounds{};

    // Real game window resolution
    SDL_Rect m_rcWindowClient{};

private:
    u32 Timer_MM_Delta{};
    CTimer_paused Timer;
    CTimer_paused TimerGlobal;
    CTimer TimerMM;
    PictureSettings picture_settings;

    void SetupStates();

public:
    // Seconds a frame counts for at most, however long it took.
    static constexpr float LongestFrame = 0.25f;

    // Main window
    SDL_Window* m_sdlWnd{};

    // Engine flow-control
    u32 dwFrame{};
    u32 dwPrecacheFrame{};
    u32 dwPrecacheTotal{};

    // Rendering resolution
    u32 dwWidth{};
    u32 dwHeight{};
    // The size the 3D scene is rendered at before an upscaler brings it to dwWidth x dwHeight
    // (the renderer sets it before its targets are created); equal to it without an upscaler.
    u32 dwRenderWidth{};
    u32 dwRenderHeight{};
    // Frames shown per frame rendered: 2..4 while frame generation runs, else 1 (the renderer
    // sets it). The FPS limiter paces rendered frames, so its limit keeps counting shown ones.
    u32 dwFramesPerRender{ 1 };

    float fWidth_2{};
    float fHeight_2{};

    bool b_is_Ready{};
    bool b_is_Active{};
    bool b_is_InFocus{};

    bool m_bNearer{};

public:
    void SetNearer(bool enabled)
    {
        if (enabled && !m_bNearer)
        {
            m_bNearer = true;
            mProject.c.z -= EPS_L;
        }
        else if (!enabled && m_bNearer)
        {
            m_bNearer = false;
            mProject.c.z += EPS_L;
        }
        GEnv.Render->SetCacheXform(mView, mProject);
    }

public:
    // How deep a thing lies that is drawn over the world; the deeper is drawn first. The small depths are the content's:
    // a tutorial says its own (render_prio).
    enum OverlayDepth : int
    {
        OverlayMarks = 4'000'000, // the marks of objects under a debugger's eye
        OverlayDebugLines = 3'000'000,
        OverlayStatistics = 2'000'000,
        OverlayCarriedItem = 1'000'000,
        OverlayMenu = 4,
        OverlayLoadingScreen = 0,
        OverlayTutorial = -2,
        OverlayCursor = -3,
    };
    CallList<pureRender> overlays;

    CallList<pureAppActivate> seqAppActivate;
    CallList<pureAppDeactivate> seqAppDeactivate;
    CallList<pureDeviceReset> seqDeviceReset;
    CallList<pureUIReset> seqUIReset;

private:
    struct RenderDeviceStatistics
    {
        CStatTimer RenderTotal; // the picture
        CStatTimer EngineTotal; // the frame before it
        float fFPS, fRFPS, fTPS; // FPS, RenderFPS, TPS

        RenderDeviceStatistics()
        {
            fFPS = 30.f;
            fRFPS = 30.f;
            fTPS = 0;
        }
    };

    RenderDeviceStatistics stats;
    CStats* Statistic{};

public:
    // Engine flow-control
    float fTimeDeltaReal{};
    // Wall-clock frame delta. fTimeDeltaReal comes off the game timer and follows time_factor;
    // input repeat and UI animation must not.
    float fTimeDeltaUnscaled{};
    FrameClock clock; // the frame's times follow from it
    xray::frame::SpareTime spare_time; // for the systems of the End phase
    u32 dwTimeContinual{};
    float ContinualSeconds() const { return dwTimeContinual * 0.001f; }

    // Cameras & projection
    Fvector vCameraPosition{};
    Fvector vCameraDirection{};
    Fvector vCameraTop{};
    Fvector vCameraRight{};

    Fmatrix mView{};
    Fmatrix mInvView{};
    Fmatrix mProject{};
    Fmatrix mFullTransform{};
    Fmatrix mInvFullTransform{};

    // Copies of corresponding members. Used for synchronization.
    Fvector vCameraPositionSaved{};
    Fvector vCameraDirectionSaved{};
    Fvector vCameraTopSaved{};
    Fvector vCameraRightSaved{};

    Fmatrix mViewSaved{};
    Fmatrix mProjectSaved{};
    Fmatrix mFullTransformSaved{};

    float fFOV{};
    float fASPECT{};

    bool m_allowWindowDrag{}; // For windowed mode

    CRenderDevice()
    {
        Timer.FollowFrameClock(true);
        TimerGlobal.FollowFrameClock(true);
        Timer.Start();
    }

    // Who stops the clock or the sounds does so under the name of his reason and lets go of his own hold alone
    // (pauseMngr); `of` tells one of a kind from another.
    void Pause(bool bOn, bool bTimer, bool bSound, pcstr reason, const void* of = nullptr);
    // They go on over whoever holds them, until this one is through: Pause(false, ...) of the same reason.
    void Run(bool bTimer, bool bSound, pcstr reason, const void* of = nullptr);
    // The world goes on, whoever has stopped it.
    void Resume();
    void TogglePause(pcstr reason);
    bool Paused();
    static constexpr pcstr OutOfFocus = "out of focus"; // the window, while nobody plays in it

public:
    // Scene control
    void ProcessFrame();

    void PreCache(u32 amount, bool wait_user_input);

    bool BeforeFrame();
    // The frame's number, its times and its interface of windows.
    void AdvanceClock();

    void OnCameraUpdated();
    // The interface has said its last word: its windows are closed, the matrices of the picture are made.
    void FixView();
    void DoRender();
    bool RenderBegin();
    void RenderEnd();

    // Mode control
    IC CTimer_paused* GetTimerGlobal() { return &TimerGlobal; }
    u32 TimerAsync() { return u32(TimerGlobal.GetElapsed_ms()); }
    u32 TimerAsync_MMT() { return u32(TimerMM.GetElapsed_ms()) + Timer_MM_Delta; }
    // dwTimeContinual as it is now, between frames too (a loading screen drawn while a level loads)
    u32 TimeContinualNow() const;

public:
    // Creation & Destroying
    void Create();
    void Destroy();

    // What for goes into the log with the time it took.
    void Reset(pcstr what_for);
    // The picture's settings changed since the renderer's targets were made, by name.
    [[nodiscard]] xr_string ChangedPictureSettings() const { return picture_settings.Changed(); }

    void Run();
    void Shutdown();

    void ProcessEvent(const SDL_Event& event);
    void OnWindowActivate(SDL_Window* window, bool activated);

    void UpdateWindowProps();
    void UpdateWindowRects();
    void SelectResolution(bool windowed);

    // The window.
    void Initialize();
    void Finalize();

    void InitializeImGui();
    void DestroyImGui();

    // The settings and the menu name a monitor by its place in SDL's list, the primary one first; SDL names it by an
    // identifier, a new one each time it is plugged in.
    static u32 MonitorCount();
    static u32 MonitorOfDisplay(SDL_DisplayID display);
    static SDL_DisplayID DisplayOfMonitor(u32 monitor);
    // A rate as Windows, the menu and user.ltx write it: whole, a television's (59.94, 119.88) rounded down, which keeps it
    // apart from the plain one beside it.
    static u32 WholeRate(float rate);

    void FillVideoModes();
    void CleanupVideoModes();

    const RenderDeviceStatistics& GetStats() const { return stats; }
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);

    void SetWindowDraggable(bool draggable);
    bool IsWindowDraggable() const { return m_allowWindowDrag; }

    void* GetApplicationWindowHandle() const override;
    SDL_Window* GetApplicationWindow() override;
    void OnErrorDialog(bool beforeDialog) override;
    void OnFatalError() override;

    void time_factor(const float time_factor);

    IC float time_factor() const
    {
        VERIFY(Timer.time_factor() == TimerGlobal.time_factor());
        return (Timer.time_factor());
    }

private:
    void CalcFrameStats();

public:
    [[nodiscard]]
    auto& editor() { return m_editor; }

    [[nodiscard]]
    auto editor_mode() const { return m_editor.holds_world(); }

    [[nodiscard]]
    auto GetImGuiContext() const { return m_imgui_context; }
    // Whether ImGui may be drawn with between the clock and the view of this frame.
    bool imgui_frame() const { return m_imgui_frame; }

public:
    struct ImGuiViewportData
    {
        SDL_Window* Window;
        bool        WindowOwned;

        ImGuiViewportData(SDL_Window* window) : Window(window), WindowOwned(false) {}

        ImGuiViewportData(ImVec2 pos, ImVec2 size, SDL_WindowFlags flags)
        {
            Window = SDL_CreateWindow("ImGui Viewport (no title yet)", (int)size.x, (int)size.y, flags);
            SDL_SetWindowPosition(Window, (int)pos.x, (int)pos.y);
            WindowOwned = true;
        }

        ~ImGuiViewportData()
        {
            if (Window && WindowOwned)
            {
                SDL_DestroyWindow(Window);
            }
        }
    };

private:
    xray::editor::ide m_editor;

    ImGuiContext* m_imgui_context{};
    IImGuiRender* m_imgui_render{};
    bool m_imgui_frame{};
    bool m_imgui_up{}; // a window of ImGui was up as the last frame began

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

extern CRenderDevice Device;

extern bool g_bBenchmark;
// Seconds a frame advances the device timers by (r__capture ... cine), 0 = wall clock.
extern float g_frame_clock_dt;

class CLoadScreenRenderer : public pureRender
{
public:
    void OnFrame();
    void OnRender() override;

    void Start(bool b_user_input);
    void Stop();

    bool IsActive() const { return m_registered; }
    bool NeedsUserInput() const { return m_need_user_input; }

private:
    bool m_registered{};
    bool m_need_user_input{};
};
extern CLoadScreenRenderer load_screen_renderer;

class CDeviceResetNotifier : public pureDeviceReset
{
public:
    CDeviceResetNotifier() { Device.seqDeviceReset.Add(this); }
    virtual ~CDeviceResetNotifier() { Device.seqDeviceReset.Remove(this); }
};

class CUIResetNotifier : public pureUIReset
{
public:
    CUIResetNotifier()
    {
        Device.seqUIReset.Add(this);
    }

    virtual ~CUIResetNotifier()
    {
        Device.seqUIReset.Remove(this);
    }
};

#endif
