// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "EngineServices.h"
#include "GameConfig.h"
#include "StartupProfile.h"

#include "Include/xrRender/xrRender.h"
#include "xrEngine/Profile/EffectsTool.h"
#include "xrEngine/Profile/ProfilerTool.h"
#include "xrEngine/Profile/TuningTool.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/DiskFiles.h"
#include "xrCore/Platform/Shortcuts.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrXms/xms_catalog.h"

#include "IGame_Persistent.h"
#include "LightAnimLibrary.h"
#include "XR_IOConsole.h"
#include "discord_presence.h"
#include "grizzly_splash.h"
#include "xrXms/Layers.h"

#include <array>
#include <filesystem>
#include <optional>

namespace xray::start
{
namespace
{
pcstr s_command_line = "";
DiscordPresence s_presence;

bool asked_for(pcstr key) { return strstr(s_command_line, key); }

// (The gamepads are started by xrDevices, on the thread that reads them.)
void start_sdl() { R_ASSERT3(SDL_Init(SDL_INIT_VIDEO), "Unable to initialize SDL", SDL_GetError()); }

void start_input()
{
    pInput = xr_new<CInput>(!asked_for("-i"));
    pInput->Listen(!asked_for("-no_gamepad"));
}

void start_splash()
{
    if (!asked_for("-nosplash"))
        grizzly_splash_show(!asked_for("-splashnotop"));
}

void start_core()
{
    string_path fsgame = "";
    constexpr pcstr key = "-fsltx ";
    if (pcstr value = strstr(s_command_line, key))
    {
        value += xr_strlen(key);
        // A quoted path may hold spaces (a config under a user's profile).
        // The widths keep a value inside the smallest string_path (Windows: 520 bytes).
        if (*value == '"')
            scan(value + 1, until("\"", fsgame));
        else
            scan(value, until(" ", fsgame));
    }
    XMS::Install();
    Core.Initialize("Grizzly", s_command_line, true, *fsgame ? fsgame : nullptr);
    StartupProfileLogReady();
}

// The shader caches under the engine's old names and the caches that the store of cooked data stands in for are read by
// nothing any more, nor are the indices of archives that are gone: megabytes a player would never find to delete. The game
// starts and ends without waiting for it.
void remove_stale_caches()
{
    string_path app_data;
    FS.update_path(app_data, "$app_data_root$", "");
    TaskScheduler->AddJob(JobPriority::Low, "stale caches", [folder = xr_string(app_data)] {
        std::error_code error;
        for (pcstr name : {"shaders_cache_oxr", "shaders_cache_xfr", "cdb_cache", "cache/trees", "cache/autolod", "cache/clusters"})
            std::filesystem::remove_all(DiskPath(folder.c_str()) / name, error);
        CLocatorAPI::delete_orphan_indices(folder.c_str());
    });
}

void start_configuration()
{
    ComposeGameConfig();
    // Adjust player & computer name for Asian
    if (pSettings->line_exist("string_table", "no_native_input"))
    {
        xr_strcpy(Core.UserName, sizeof(Core.UserName), "Player");
        xr_strcpy(Core.CompName, sizeof(Core.CompName), "Computer");
    }
}

void start_console()
{
    Console = xr_new<CConsole>();
    Console->Initialize();
    xr_strcpy(Console->ConfigFile, "user.ltx");
    constexpr pcstr key = "-ltx ";
    if (pcstr value = strstr(Core.Params, key))
        scan(value + xr_strlen(key), until(" ", Console->ConfigFile));
    CrashReporter::SetUserConfig(Console->ConfigFile);
}

struct Tools
{
    profile::ProfilerTool profiler;
    profile::TuningTool tuning;
    profile::EffectsTool effects;
};
std::optional<Tools> s_tools;

void start_renderer()
{
    // Vulkan, the game's one renderer: what an older user.ltx says of the renderer is not read.
    Console->Execute("renderer renderer_r6");
    xray::render::Install();
}

void apply_player_settings()
{
    // user.ltx is the player's: in protected mode no script may write it (MOD_CATALOG 9.3)
    XMS::Protect::OriginScope scope(XMS::Protect::Origin::Player);
    Console->Execute("default_controls");
    Console->KeepDefaults();
    // Settings of a version that had one volume for all music: the menu stays as loud as it was.
    psSoundVMenu = -1.f;
    Console->ExecuteScript(Console->ConfigFile);
    if (psSoundVMenu < 0.f)
        psSoundVMenu = psSoundVMusic;
}

void start_game()
{
    g_pGamePersistent = xrGame::CreatePersistent();
    StartupProfileCheckpoint("the persistent part");
    g_pGamePersistent->OnAppStart();
}

void stop_game()
{
    // A signal, or the display that goes, ends the program past the game's own events, with a level there or half loaded.
    if (g_pGamePersistent->LeaveLevel())
        g_pGamePersistent->Disconnect();
    Device.PreCache(0, false);
    g_pGamePersistent->OnAppEnd();
    xr_delete(g_pGamePersistent);
}

void run_command_line()
{
    XMS::Protect::OriginScope scope(XMS::Protect::Origin::Player);
    for (pcstr key : {"-start ", "-load "})
        if (pcstr command = strstr(Core.Params, key))
            Console->Execute(command + 1);
}

constexpr Lane beside = Lane::Beside;

constexpr Service services[]{
    {"renderer's adapters", {}, &xray::render::Prepare},
    {"crash handler", {}, [] { xrDebug::Initialize(s_command_line); }, &xrDebug::Finalize},
    {"crash reporter", {"crash handler"}, &CrashReporter::Start, nullptr, beside},
    {"SDL", {"crash handler"}, &start_sdl, &SDL_Quit},
    {"accessibility shortcuts", {}, &Platform::quiet_accessibility_shortcuts, &Platform::restore_accessibility_shortcuts},
    {"splash", {"SDL"}, &start_splash, &grizzly_splash_hide},
    {"core", {"crash handler", "SDL"}, &start_core, [] { Core._destroy(); }},
    {"stale caches", {"core"}, &remove_stale_caches},
    {"sound devices", {"core"}, [] { Engine.Sound.CreateDevicesList(); }, [] { Engine.Sound.Destroy(); }, beside},

    {"engine", {"core"}, [] { Engine.Initialize(); }, [] { Engine.Destroy(); }},
    {"ImGui", {"core"}, [] { Device.InitializeImGui(); }, [] { Device.DestroyImGui(); }},
    {"window", {"core", "ImGui"}, [] { Device.Initialize(); }, [] { Device.Finalize(); }},
    // What a gamepad says is read by the data of the engine from its first event on.
    {"input", {"window", "configuration"}, &start_input, [] { xr_delete(pInput); }, beside},
    {"configuration", {"core"}, &start_configuration, &DropGameConfig},
    {"light animations", {"configuration"}, [] { LALib.OnCreate(); }, [] { LALib.OnDestroy(); }, beside},
    // What the streamer mode keeps from playing. The game's list is a config, which is read on this thread.
    {"sound rights", {"configuration"}, &snd_rights_read},
    {"sound tables", {"configuration"}, [] { Engine.Sound.ReadTables(); }},

    {"console", {"engine", "configuration"}, &start_console, [] { xr_delete(Console); }},
    {"tools", {"window", "console"}, [] { s_tools.emplace(); }, [] { s_tools.reset(); }},
    {"renderer", {"renderer's adapters", "console"}, &start_renderer},
    {"game's commands", {"renderer", "input", "ImGui"}, &xrGame::Initialize, &xrGame::Finalize},
    {"player's settings", {"game's commands", "window", "sound devices"}, &apply_player_settings},
    {"sound", {"player's settings", "sound rights", "sound tables"}, [] { Engine.Sound.Create(); }, nullptr, beside},
    {"render device", {"player's settings", "window"}, [] { Device.Create(); }, [] { Device.Destroy(); }},
    // Written before the render device goes: whatever a driver does at the end, they are safe.
    {"player's settings to keep", {"render device"}, nullptr, [] { Console->Execute("cfg_save"); }},
    {"game", {"player's settings to keep", "sound", "light animations"}, &start_game, &stop_game},
    {"command line", {"game"}, &run_command_line},
    {"Discord presence", {"game"}, [] { s_presence.start(); }, [] { s_presence.stop(); }},
};
} // namespace

std::span<const Service> engine_services(pcstr command_line)
{
    s_command_line = command_line;
    return services;
}

void give_back_system_settings() { Platform::restore_accessibility_shortcuts(); }
} // namespace xray::start
