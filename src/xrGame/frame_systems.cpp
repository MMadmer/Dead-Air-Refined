// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "frame_systems.h"

#include "GamePersistent.h"
#include "HUDManager.h"
#include "Level.h"
#include "MainMenu.h"
#include "da_opt_bench.h"
#include "debris.h"
#include "light_fixture.h"
#include "mt_config.h"
#include "surface_fx.h"

#include "xrEngine/EngineAPI.h"
#include "xrPhysics/IPHWorld.h"

namespace GameFrame
{
WorkQueue offline_life{WorkQueue::Order::OneByOne};
Perception::Sight sight;
WorkQueue creatures{WorkQueue::Order::ByKey};
WorkQueue bullets{WorkQueue::Order::OneByOne};
WorkQueue level_sounds{WorkQueue::Order::OneByOne};

Nav::Service paths{{
    .start = [](Nav::Agent& agent, const void* creature) { creatures.add<&Nav::Agent::work>(&agent, creature); },
    .stop = [](Nav::Agent& agent) { creatures.cancel<&Nav::Agent::work>(&agent); },
}};

CallList<pureFrame> windows;

namespace
{
using namespace xray::frame;

void run_ambience()
{
    if (g_pGameLevel && g_pGameLevel->bReady)
        GamePersistent().UpdateAmbience();
}

void run_physics()
{
    if (physics_world())
        physics_world()->OnFrame();
}

void run_main_menu()
{
    if (CMainMenu* menu = MainMenu())
        menu->OnFrame();
}

void run_game_interface()
{
    if (g_pGameLevel && g_pGameLevel->pHUD)
        HUD().UpdateGameUI();
}

void run_sight() { sight.run(!g_mt_config.test(mtAiVision)); }

void run_network()
{
    if (g_pGameLevel && !Device.Paused())
        g_pGameLevel->net_Update();
}

constexpr u32 rules = Data::Scripts | Data::Offline | Data::Objects | Data::Carried | Data::Poses | Data::Minds | Data::Bullets |
    Data::Map | Data::Sounds | Data::Windows;

constexpr System game_systems[]{
    {"ambience", Phase::Schedule, &run_ambience, Data::Clock | Data::Objects | Data::View, Data::Weather | Data::Sounds | Data::Picture,
        "scheduler"},

    {"physics", Phase::Physics, &run_physics, Data::Clock, Data::Bodies | Data::Objects | Data::Poses | Data::Sounds | Data::Picture},

    {"debris", Phase::PostPhysics, &debris::update, Data::Clock | Data::Objects | Data::Bodies, Data::Poses | Data::Picture},
    {"surface contacts", Phase::PostPhysics, &surface_fx::play, Data::Clock | Data::Objects | Data::Bodies,
        Data::Minds | Data::Sounds | Data::Picture},
    {"light fixtures", Phase::PostPhysics, &LightFixture::update_all, Data::Clock | Data::Objects, Data::Poses | Data::Picture},

    {"main menu", Phase::Interface, &run_main_menu, Data::Clock | Data::Devices, rules | Data::View | Data::Picture},
    {"game interface", Phase::Interface, &run_game_interface, Data::Clock | Data::Devices, rules},
    {"windows", Phase::Interface, [] { windows.Process(); }, Data::Clock | Data::Devices, rules},

    {"sight", Phase::Beside, &run_sight, Data::Clock | Data::Weather | Data::Objects | Data::Poses, Data::Minds},
    {"creatures", Phase::Beside, [] { creatures.run(); }, Data::Clock | Data::Objects | Data::Poses,
        Data::Carried | Data::Minds | Data::Sounds},
    {"bullets", Phase::Beside, [] { bullets.run(); }, Data::Clock | Data::Objects | Data::Poses, Data::Bullets | Data::Sounds},
    {"level sounds", Phase::Beside, [] { level_sounds.run(); }, Data::Clock | Data::View, Data::Sounds},
    // After the eyes and the paths: what its scripts change in a live creature is for the questions of the next frame.
    {"offline life", Phase::Beside, [] { offline_life.run(); }, Data::Clock | Data::Objects, Data::Scripts | Data::Offline},
    {"network", Phase::Beside, &run_network, Data::Clock | Data::Objects | Data::Minds, Data::Scripts | Data::Offline},

    {"paths", Phase::End, [] { paths.deliver(Device.dwTimeGlobal); }, Data::Clock | Data::Objects, Data::Minds},
    {"frame bench", Phase::End, &da_opt_bench_frame, Data::Clock},
};

constexpr Overlap game_overlaps[]{
    {"picture", "creatures", Data::Carried,
        "the hands change what an item does; its place is computed once a frame from the same bones, for the picture and for a shot"},
};
} // namespace
} // namespace GameFrame

namespace xrGame
{
xray::frame::Table FrameTable() { return {GameFrame::game_systems, GameFrame::game_overlaps}; }
} // namespace xrGame
