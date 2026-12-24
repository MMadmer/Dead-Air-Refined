// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "FrameSystems.h"

#include "Engine.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"
#include "XR_IOConsole.h"
#include "da_climate.h"
#include "da_ice.h"
#include "da_season.h"
#include "da_snow_field.h"
#include "device.h"
#include "xr_input.h"
#include "xrAssets/Lane.h"
#include "xrCore/Animation/PosePhase.h"
#include "xrCore/Threading/TaskManager.hpp"

namespace xray::frame
{
namespace
{
// One season's day, one snow state and one list of its marks for everything of the frame. The weather and what it left
// come before the snow that reads them (docs/dead-air/WEATHER.md).
void run_seasons()
{
    da_season_frame();
    da_climate_frame();
    da_ice_frame();
    da_snow_stamps_publish();
    da_snow_frame_update();
}

void run_input()
{
    if (pInput)
        pInput->OnFrame();
}

// What the loaders brought is finished before the renderer makes use of it: a millisecond of a frame in play, as much as
// there is behind the loading screen. There the work of the background has the whole processor too.
void run_assets()
{
    constexpr u32 IN_PLAY_US = 1000, LOADING_US = 100000;
    const bool in_play = g_pWorld && g_pWorld->bReady && !Device.dwPrecacheFrame;
    TaskScheduler->SetInPlay(in_play);
    Assets::lane().all_at_work(!in_play);
    Assets::lane().pump(in_play ? IN_PLAY_US : LOADING_US);
}

void run_console()
{
    if (Console->bVisible && Device.imgui_frame())
        Console->OnFrame();
}

void run_scheduler()
{
    // An allowance is of the wall clock, which no two runs of a replay share.
    if (g_pWorld && g_pWorld->bReady && !Device.Paused())
        Engine.Sheduler.Update(Device.dwTimeGlobal, Device.dwPrecacheFrame != 0 || CTimerBase::FrameClockActive());
}

void run_world()
{
    if (g_pWorld && g_pWorld->Updates())
        g_pWorld->OnFrame();
}

void run_last_look()
{
    if (pInput && g_pGameLevel && g_pGameLevel->Objects.LastWaits())
        pInput->LastLook();
}

void run_player()
{
    if (g_pGameLevel && g_pGameLevel->Objects.LastWaits())
        g_pGameLevel->Objects.UpdateLast();
}

void run_listener()
{
    GEnv.Sound->listen(Device.vCameraPosition, Device.vCameraDirection, Device.vCameraTop);
}

void run_loading_screen()
{
    if (load_screen_renderer.IsActive())
        load_screen_renderer.OnFrame();
}

void run_editor()
{
    if (Device.imgui_frame())
        Device.editor().OnFrame();
}

constexpr u32 thinking = Data::Scripts | Data::Offline | Data::Objects | Data::Carried | Data::Poses | Data::Minds | Data::Bodies |
    Data::Bullets | Data::Map | Data::Sounds | Data::Windows | Data::View;

constexpr System systems[]{
    {"clock", Phase::Input, [] { Device.AdvanceClock(); }, 0, Data::Clock | Data::Windows},
    {"input", Phase::Input, &run_input, Data::Clock, Data::Devices | thinking},

    {"seasons", Phase::Time, &run_seasons, Data::Clock | Data::Objects | Data::View, Data::Clock | Data::Weather},
    {"assets", Phase::Time, &run_assets, Data::Clock, Data::Picture},
    {"renderer", Phase::Time, [] { GEnv.Render->OnFrame(); }, Data::Clock | Data::Weather, Data::Picture},
    {"events", Phase::Time, [] { Engine.Event.OnFrame(); }, Data::Clock, thinking | Data::Picture},
    {"persistent", Phase::Time, [] { g_pGamePersistent->OnFrame(); }, Data::Clock,
        thinking | Data::Clock | Data::Weather | Data::Picture},
    {"console", Phase::Time, &run_console, Data::Clock | Data::Devices, Data::Windows},

    {"scheduler", Phase::Schedule, &run_scheduler, Data::Clock | Data::Weather | Data::Devices, thinking},

    {"world", Phase::Objects, &run_world, Data::Clock | Data::Devices, thinking | Data::Weather | Data::Tracers | Data::Picture},

    // The one the player looks through, last of the objects and by all the devices have told until now: his camera, his
    // hands and his shots see one view.
    {"last look", Phase::Camera, &run_last_look, Data::Clock, Data::Devices | thinking},
    {"player", Phase::Camera, &run_player, Data::Clock | Data::Devices, thinking | Data::Weather | Data::Tracers | Data::Picture},
    {"listener", Phase::Camera, &run_listener, Data::Clock | Data::View, Data::Sounds},

    {"loading screen", Phase::Interface, &run_loading_screen, Data::Clock, Data::Windows},
    {"editor", Phase::Interface, &run_editor, Data::Clock | Data::Devices, thinking | Data::Weather},
    {"view", Phase::Interface, [] { Device.FixView(); }, Data::Clock, Data::View | Data::Windows | Data::Picture},
    {"particles", Phase::Interface, [] { g_pGamePersistent->UpdateParticles(); }, Data::Clock | Data::Weather | Data::Objects,
        Data::Picture},

    // The motions advance and tell the ends they come to, which the game answers at once.
    {"poses", Phase::Pose, [] { poses::phase().publish(); }, Data::Clock | Data::Objects | Data::Bodies, thinking},

    {"picture", Phase::Render, [] { Device.DoRender(); },
        Data::Clock | Data::Weather | Data::Objects | Data::Poses | Data::Tracers | Data::View | Data::Windows,
        Data::Carried | Data::Windows | Data::Picture},

    {"sound", Phase::Beside, [] { GEnv.Sound->update(); }, Data::Clock | Data::Objects, Data::Sounds},

    {"late motion ends", Phase::End, [] { poses::phase().release(); }, Data::Clock, thinking},
};
} // namespace

Table engine_table() { return {systems}; }
} // namespace xray::frame
