//-----------------------------------------------------------------------------
// File: x_ray.cpp
//
// Programmers:
// Oles - Oles Shishkovtsov
// AlexMX - Alexander Maksimchuk
//-----------------------------------------------------------------------------
#include "stdafx.h"
#include "xrCore/Animation/AnimationBlendSettings.hpp"

#include "Include/xrRender/xrRender.h"
#include "x_ray.h"

#include "embedded_resources_management.h"
#include "grizzly_splash.h"

#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/XMS/xms_catalog.h"
#include "xrCore/XMS/xms_core.h"
#include "xrCore/XMS/xms_ltx.h"

#include "IGame_Persistent.h"
#include "LightAnimLibrary.h"
#include "XR_IOConsole.h"

#include "AccessibilityShortcuts.hpp"

#include <filesystem>
#include <locale>
#include <thread>

#include "xrCore/Text/StringConversion.hpp"

// global variables
constexpr size_t MAX_WINDOW_EVENTS = 32;

CInifile* pGameIni = nullptr;

string512 g_sLaunchOnExit_params{};
string512 g_sLaunchOnExit_app{};
string_path g_sLaunchWorkingFolder{};

namespace
{
constexpr size_t MAX_STARTUP_PROFILE_ENTRIES = 32;

struct StartupProfileEntry
{
    pcstr stage{};
    std::chrono::steady_clock::time_point time{};
};

struct StartupProfileState
{
    std::chrono::steady_clock::time_point start{};
    std::array<StartupProfileEntry, MAX_STARTUP_PROFILE_ENTRIES> entries{};
    size_t count{};
    size_t reportedCount{};
    bool started{};
    bool menuRendered{};
    bool finished{};
};

StartupProfileState startupProfile;

}

void StartupProfileBegin()
{
    startupProfile = {};
    startupProfile.start = std::chrono::steady_clock::now();
    startupProfile.started = true;
}

void StartupProfileCheckpoint(pcstr stage)
{
    if (!startupProfile.started || startupProfile.finished || startupProfile.count == startupProfile.entries.size())
        return;

    startupProfile.entries[startupProfile.count++] = { stage, std::chrono::steady_clock::now() };

    // Logging becomes available after Core initializes, so the second checkpoint also reports SDL initialization.
    if (startupProfile.count < 2)
        return;

    while (startupProfile.reportedCount < startupProfile.count)
    {
        const size_t index = startupProfile.reportedCount++;
        const auto previous = index ? startupProfile.entries[index - 1].time : startupProfile.start;
        const auto stageElapsed =
            std::chrono::duration<double, std::milli>(startupProfile.entries[index].time - previous);
        const auto totalElapsed =
            std::chrono::duration<double, std::milli>(startupProfile.entries[index].time - startupProfile.start);
        Msg("* Startup checkpoint: %7.2f ms stage, %7.2f ms total - %s",
            stageElapsed.count(), totalElapsed.count(), startupProfile.entries[index].stage);
    }
}

void StartupProfileMenuRendered()
{
    startupProfile.menuRendered = true;
}

void StartupProfileFinishAfterPresent()
{
    if (!startupProfile.started || !startupProfile.menuRendered || startupProfile.finished)
        return;

    StartupProfileCheckpoint("First menu frame presented");
    startupProfile.finished = true;

    const auto total =
        std::chrono::duration<double, std::milli>(startupProfile.entries[startupProfile.count - 1].time - startupProfile.start);
    Msg("* Startup profile total: %.2f ms", total.count());
    FlushLog();
}

template <typename T>
void InitConfig(T& config, pcstr name, bool fatal = true,
    bool readOnly = true, bool loadAtStart = true, bool saveAtEnd = true,
    u32 sectCount = 0)
{
    string_path fname;
    FS.update_path(fname, "$game_config$", name);
    config = xr_new<CInifile>(fname, readOnly, loadAtStart, saveAtEnd, sectCount);

    CHECK_OR_EXIT(config->section_count() || !fatal,
        make_string("Cannot find file %s.\nReinstalling application may fix this problem.", fname));
}

void InitSettings()
{
    // XMS: cross-layer duplicate sections merge instead of Fatal while the
    // config tree is being composed
    XMS::SetLtxMergeEnabled(XMS::Active());

    InitConfig(pSettings, "system.ltx");
    // The engine settings file was named after the engine, so it is renamed with it. An
    // installation or an addon that still ships an old name keeps working: the new name is
    // preferred, then the old ones, newest first.
    {
        pcstr engineIni = GRIZZLY_INI_FILE;
        string_path fname;
        FS.update_path(fname, "$game_config$", GRIZZLY_INI_FILE);
        if (!FS.exist(fname))
        {
            for (pcstr legacy : GRIZZLY_INI_FILE_LEGACY)
            {
                FS.update_path(fname, "$game_config$", legacy);
                if (FS.exist(fname))
                {
                    engineIni = legacy;
                    break;
                }
            }
        }
        InitConfig(pSettingsGrizzly, engineIni, false, true, true, false);
    }
    InitConfig(pGameIni, "game.ltx");

    // Human NPC AI data goes in before the module stage, so that XMS module configs and .ltxp patches land on top
    // of it. The overlay path keeps "[a]:b" parents: they are copied at parse time from sections read earlier.
    if (FS.exist("$game_config$", "dead_air_x64_ai.ltx"))
    {
        if (IReader* R = FS.r_open("$game_config$", "dead_air_x64_ai.ltx"))
        {
            string_path dir;
            FS.update_path(dir, "$game_config$", "");
            const_cast<CInifile*>(pSettings)->xms_load_overlay(R, "dead_air_x64_ai.ltx", dir);
            FS.r_close(R);
        }
    }

    // Refined compat: engine-shipped item sections (the 3D PDA animator item, the item scenes'
    // HUD sections) merged on top of system.ltx through the same overlay path XMS uses. No DA
    // file is overridden; the files are optional and live in the compatibility archive. They
    // are the game's own sections, so they go in before the module stage: a module's overlay
    // inherits them and its patches find them, as on every other section of the game. They only
    // add sections, so a game without modules reads the same either way.
    for (pcstr overlay : {"dead_air_x64_pda3d_items.ltx", "dead_air_x64_animations.ltx"})
    {
        if (!FS.exist("$game_config$", overlay))
            continue;
        if (IReader* R = FS.r_open("$game_config$", overlay))
        {
            string_path dir;
            FS.update_path(dir, "$game_config$", "");
            const_cast<CInifile*>(pSettings)->xms_load_overlay(R, overlay, dir);
            FS.r_close(R);
        }
    }

    // Refined compat: keys of the game's own sections (the aim zoom). Each one is set on its section
    // as the game's own line and reaches what inherits it; a section the game does not have is
    // skipped, the data may name more than is installed. Before the module stage, like the above.
    for (pcstr patch : {"dead_air_x64_aim_zoom.ltx"})
    {
        if (!FS.exist("$game_config$", patch))
            continue;
        string_path path;
        FS.update_path(path, "$game_config$", patch);
        const CInifile keys(path, TRUE, TRUE, FALSE);
        u32 set = 0, skipped = 0;
        for (const CInifile::Sect* section : keys.sections())
        {
            if (!pSettings->section_exist(section->Name))
            {
                ++skipped;
                continue;
            }
            for (const auto& [key, value] : section->Data)
                if (key.size())
                {
                    const_cast<CInifile*>(pSettings)->xms_set_line(
                        section->Name.c_str(), key.c_str(), value.c_str(), nullptr, 0);
                    ++set;
                }
        }
        Msg("* [config] %s: %u key(s) set, %u section(s) the game does not have", patch, set, skipped);
    }

    // module items, config overlays + .ltxp directive patches on top of system.ltx
    XMS::ApplyConfigStage(const_cast<CInifile*>(pSettings));
    // the two configs read before the stage take what modules patch of their files like any later one
    pGameIni->xms_apply_file_patches();
    const_cast<CInifile*>(pSettingsGrizzly)->xms_apply_file_patches();

    AnimationBlend::LoadSettings(pSettings);
}

void InitConsole()
{
    Console = xr_new<CConsole>();
    Console->Initialize();
    xr_strcpy(Console->ConfigFile, "user.ltx");
    if (strstr(Core.Params, "-ltx "))
    {
        string64 c_name;
        sscanf(strstr(Core.Params, "-ltx ") + strlen("-ltx "), "%[^ ] ", c_name);
        xr_strcpy(Console->ConfigFile, c_name);
    }
}

void destroySettings()
{
    auto s = const_cast<CInifile**>(&pSettings);
    xr_delete(*s);

    auto so = const_cast<CInifile**>(&pSettingsGrizzly);
    xr_delete(*so);

    xr_delete(pGameIni);
}

void destroyConsole()
{
    Console->Execute("cfg_save");
    Console->Destroy();
    xr_delete(Console);
}

void execUserScript()
{
    // user.ltx is the player's: in protected mode no script may write it (MOD_CATALOG 9.3)
    XMS::Protect::OriginScope scope(XMS::Protect::Origin::Player);
    Console->Execute("default_controls");
    Console->ExecuteScript(Console->ConfigFile);
}

constexpr pcstr FRAME_MARK_APPLICATION_STARTUP = "Application startup";
constexpr pcstr FRAME_MARK_APPLICATION_SHUTDOWN = "Application shutdown";
constexpr pcstr FRAME_MARK_APPLICATION_RUN = "Application run";

CApplication::CApplication(pcstr commandLine)
{
    Threading::SetCurrentThreadName("Primary thread");
    xray::render::Prepare();
    xrDebug::Initialize(commandLine);
    StartupProfileCheckpoint("Crash handler ready");
    {
        u32 flags = SDL_INIT_VIDEO;
        if (!strstr(commandLine, "-no_gamepad"))
            flags |= SDL_INIT_GAMEPAD;
        R_ASSERT3(SDL_Init(flags), "Unable to initialize SDL", SDL_GetError());
    }
    StartupProfileCheckpoint("SDL initialized");

    AccessibilityShortcuts shortcuts;
    shortcuts.Disable();

    if (!strstr(commandLine, "-nosplash"))
    {
        const bool topmost = !strstr(commandLine, "-splashnotop");
        ShowSplash(topmost);
    }

    pcstr fsltx = "-fsltx ";
    string_path fsgame = "";
    if (strstr(commandLine, fsltx))
    {
        const size_t sz = xr_strlen(fsltx);
        pcstr value = strstr(commandLine, fsltx) + sz;
        // A quoted path may hold spaces (a config under a user's profile).
        // The widths keep a value inside the smallest string_path (Windows: 520 bytes).
        if (*value == '"')
            sscanf(value + 1, "%519[^\"]", fsgame);
        else
            sscanf(value, "%519[^ ] ", fsgame);
    }

    Core.Initialize("Grizzly", commandLine, true, *fsgame ? fsgame : nullptr);
    StartupProfileCheckpoint("Filesystem initialized");

    const auto& inputTask = TaskScheduler->AddTask([]
    {
        const bool captureInput = !strstr(Core.Params, "-i");
        pInput = xr_new<CInput>(captureInput);
    });

    // A thread of its own: it waits for the configuration in the middle, which no task may do.
    std::atomic_bool soundConfigurationReady{};
    std::thread initializeSound = Threading::RunThread("Sound start", [&soundConfigurationReady]
    {
        Engine.Sound.CreateDevicesList();
        soundConfigurationReady.wait(false, std::memory_order_acquire);
        Engine.Sound.Create();
    });

    // The shader caches under the engine's old names and the cache of built collision are read by nothing any more:
    // they go in the background, hundreds of megabytes a player would never find to delete.
    {
        xr_vector<std::filesystem::path> stale;
        for (pcstr name : { "shaders_cache_oxr", "shaders_cache_xfr", "cdb_cache" })
        {
            string_path dir;
            FS.update_path(dir, "$app_data_root$", name);
            std::error_code ec;
            if (std::filesystem::is_directory(dir, ec))
                stale.emplace_back(dir);
        }
        if (!stale.empty())
        {
            std::thread([stale]
            {
                for (const auto& dir : stale)
                {
                    std::error_code ec;
                    std::filesystem::remove_all(dir, ec);
                }
            }).detach();
        }
    }

    InitSettings();
    StartupProfileCheckpoint("Settings initialized");
    // Adjust player & computer name for Asian
    if (pSettings->line_exist("string_table", "no_native_input"))
    {
        xr_strcpy(Core.UserName, sizeof(Core.UserName), "Player");
        xr_strcpy(Core.CompName, sizeof(Core.CompName), "Computer");
    }

    Device.InitializeImGui();
    TaskScheduler->Wait(inputTask);
    InitConsole();
    StartupProfileCheckpoint("Input, ImGui and console initialized");

    Engine.Initialize();
    StartupProfileCheckpoint("Renderer selected");
    Device.Initialize();
    StartupProfileCheckpoint("Application window initialized");

    Console->OnDeviceInitialize();

    execUserScript();
    StartupProfileCheckpoint("User configuration applied");

    // what the streamer mode keeps from playing: read before the sound engine starts, on this thread, where the
    // config reader and the modules' patches of the game's list live
    snd_rights_read();
    soundConfigurationReady.store(true, std::memory_order_release);
    soundConfigurationReady.notify_one();
    StartupProfileCheckpoint("Sound initialization released");

    // ...command line for auto start
    pcstr startArgs = strstr(Core.Params, "-start ");
    pcstr loadArgs = strstr(Core.Params, "-load ");
    if (startArgs || loadArgs)
        initializeSound.join();

    {
        XMS::Protect::OriginScope scope(XMS::Protect::Origin::Player);
        if (startArgs)
            Console->Execute(startArgs + 1);
        if (loadArgs)
            Console->Execute(loadArgs + 1);
    }

    // Initialize APP
    const auto& createLightAnim = TaskScheduler->AddTask([]
    {
        LALib.OnCreate();
    });

    Device.Create();
    StartupProfileCheckpoint("Render device created");
    if (initializeSound.joinable())
        initializeSound.join();
    TaskScheduler->Wait(createLightAnim);
    StartupProfileCheckpoint("Sound and light animations initialized");

    g_pGamePersistent = xrGame::CreatePersistent();
    StartupProfileCheckpoint("Game persistent created");
    g_pGamePersistent->OnAppStart();
    StartupProfileCheckpoint("Application startup completed");
}

CApplication::~CApplication()
{
    if (g_pGamePersistent)
    {
        Device.PreCache(0, false);
        g_pGamePersistent->OnAppEnd();
    }

    xr_delete(g_pGamePersistent);

    Engine.Event.Dump();

    xr_delete(pInput);
    destroySettings();

    LALib.OnDestroy();

    destroyConsole();

    Device.CleanupVideoModes();
    Device.DestroyImGui();
    Engine.Sound.Destroy();

    Device.Destroy();
    Engine.Destroy();

    // check for need to execute something external
    if (/*xr_strlen(g_sLaunchOnExit_params) && */ xr_strlen(g_sLaunchOnExit_app))
    {
        // CreateProcess need to return results to next two structures
        STARTUPINFO si = {};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi = {};
        // We use CreateProcess to setup working folder
        pcstr tempDir = xr_strlen(g_sLaunchWorkingFolder) ? g_sLaunchWorkingFolder : nullptr;
        CreateProcess(g_sLaunchOnExit_app, g_sLaunchOnExit_params, nullptr, nullptr, FALSE, 0, nullptr, tempDir, &si, &pi);
    }

    Core._destroy();
    {
        SDL_Quit();
    }

    xrDebug::Finalize();
}

int CApplication::Run()
{
    HideSplash();
    m_discord.start();
    Device.Run();

    for (SDL_PumpEvents(); !SDL_HasEvent(SDL_EVENT_QUIT); SDL_PumpEvents())
    {
        bool canCallActivate = false;
        bool shouldActivate = false;

        SDL_Event events[MAX_WINDOW_EVENTS];
        const int count = SDL_PeepEvents(events, MAX_WINDOW_EVENTS,
            SDL_GETEVENT, SDL_EVENT_DISPLAY_FIRST, SDL_EVENT_WINDOW_LAST);

        for (int i = 0; i < count; ++i)
        {
            const SDL_Event event = events[i];

            switch (event.type)
            {
            case SDL_EVENT_WINDOW_SHOWN:
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
            case SDL_EVENT_WINDOW_RESTORED:
            case SDL_EVENT_WINDOW_MAXIMIZED:
            case SDL_EVENT_WINDOW_HIDDEN:
            case SDL_EVENT_WINDOW_FOCUS_LOST:
            case SDL_EVENT_WINDOW_MINIMIZED:
            {
                const auto window = SDL_GetWindowFromID(event.window.windowID);
                const bool activate = event.type != SDL_EVENT_WINDOW_HIDDEN &&
                    event.type != SDL_EVENT_WINDOW_FOCUS_LOST && event.type != SDL_EVENT_WINDOW_MINIMIZED;

                if (window != Device.m_sdlWnd)
                    Device.OnWindowActivate(window, activate);
                else
                {
                    canCallActivate = true;
                    shouldActivate = activate;
                }
                continue;
            }
            } // switch (event.type)

            // Only process event in Device
            // if it wasn't processed in the switch above
            Device.ProcessEvent(event);
        } // for (int i = 0; i < count; ++i)

        // Workaround for screen blinking when there's too much timeouts
        if (canCallActivate)
        {
            Device.OnWindowActivate(Device.m_sdlWnd, shouldActivate);
        }

        Device.ProcessFrame();
    } // for (;;)

    m_discord.stop();
    Device.Shutdown();

    return 0;
}

void CApplication::ShowSplash(bool topmost)
{
    if (m_window)
        return;

    SDL_WindowFlags flags = SDL_WINDOW_BORDERLESS | SDL_WINDOW_HIDDEN;

    if (topmost)
        flags |= SDL_WINDOW_ALWAYS_ON_TOP;

    // The emblem is drawn at the window's own resolution (grizzly_splash.cpp): the window is sized by the desktop.
    int width, height;
    grizzly_splash_size(width, height);
    m_window = SDL_CreateWindow("Grizzly", width, height, flags);
    if (!m_window)
    {
        Log("~ Couldn't create the splash window:", SDL_GetError());
        return;
    }
    SDL_SetWindowPosition(m_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_ShowWindow(m_window);

    m_splash_thread = Threading::RunThread("Splash Thread", &CApplication::SplashProc, this);
    SDL_PumpEvents();
}

void CApplication::SplashProc()
{
    grizzly_splash_run(m_window, m_should_exit);
}

void CApplication::HideSplash()
{
    if (!m_window)
        return;

    m_should_exit.store(true, std::memory_order_release);
    m_splash_thread.join();

    SDL_DestroyWindow(m_window);
    m_window = nullptr;
}
