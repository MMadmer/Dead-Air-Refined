// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/frame_systems.h"

#include "player/Actor.h"
#include "level/GamePersistent.h"
#include "interface/HUDManager.h"
#include "interface/PhotoMode.h"
#include "object/Level.h"
#include "interface/MainMenu.h"
#include "run/da_opt_bench.h"
#include "object/debris.h"
#include "level/level_air.h"
#include "level/level_roads.h"
#include "level/level_surfaces.h"
#include "object/light_fixture.h"
#include "creature/movers.h"
#include "creature/stalker_matcher.h"
#include "base/ModEvents.h"
#include "base/mt_config.h"
#include "item/player_hud.h"
#include "object/presence.h"
#include "level/space_restriction_manager.h"
#include "object/surface_fx.h"
#include "run/life_game.h"
#include "script/life_script.h"

#include "creature/ai/perception/transparency.h"
#include "object/triggers/LevelTriggers.h"

#include "xrEngine/EngineAPI.h"
#include "xrPhysics/IPHWorld.h"
#include "creature/ai/perception/sight.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/Frame/WorkQueue.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"

namespace GameFrame
{
Perception::Sight sight;
WorkQueue creatures{WorkQueue::Order::ByKey};
WorkQueue bullets{WorkQueue::Order::OneByOne};
WorkQueue level_sounds{WorkQueue::Order::OneByOne};
WorkQueue carried{WorkQueue::Order::OneByOne};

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

void run_body()
{
    if (g_actor && !Device.Paused())
        g_actor->FollowBody();
}

void run_level()
{
    if (g_pGameLevel && g_pGameLevel->Updates())
        g_pGameLevel->OnViewed();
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

// Whoever came or went in this frame has, and nobody looks for a way before Beside.
void run_restrictors()
{
    if (g_pGameLevel && g_pGameLevel->bReady)
        Level().space_restriction_manager().settle();
}

void run_answers()
{
    if (g_pGameLevel && g_pGameLevel->bReady && g_pGameLevel->Updates())
        Level().AnswerInput();
}

void run_hands()
{
    if (g_player_hud)
        g_player_hud->pose();
}

void run_sight()
{
    if (!g_pGameLevel)
        return;
    CLevel& level = Level();
    level.AIStats.Vis.Begin();
    sight.run({*level.ObjectSpace.GetStaticModel(), GamePersistent().SpatialSpace, &Perception::material_transparency,
                  level.AIStats.VisQuery, level.AIStats.VisRayTests},
        !g_mt_config.test(mtAiVision));
    level.AIStats.Vis.End();
}

void run_bullets() { bullets.run(!g_mt_config.test(mtBullets)); }

void run_network()
{
    if (g_pGameLevel && !Device.Paused())
        g_pGameLevel->net_Update();
}

// On the primary thread: a finalizer destroys what a script held of the engine - an ini_file, a sound, a window.
void run_script_memory()
{
    if (g_pGameLevel)
        Level().script_gc();
}

constexpr u32 rules = Data::Scripts | Data::Offline | Data::Objects | Data::Carried | Data::Poses | Data::Minds | Data::Bullets |
    Data::Map | Data::Sounds | Data::Windows;

constexpr System game_systems[]{
    // A script that makes a thing at a press of a key takes it into the hands on the update that follows.
    {"answers to the input", Phase::Input, &run_answers, Data::Clock | Data::Devices,
        rules | Data::Bodies | Data::View | Data::Weather | Data::Picture, "input"},
    {"triggers", Phase::Schedule, &LevelTriggers::update, Data::Clock | Data::Weather | Data::Devices,
        rules | Data::Bodies | Data::View | Data::Picture, "scheduler"},
    {"ambience", Phase::Schedule, &run_ambience, Data::Clock | Data::Objects | Data::View, Data::Weather | Data::Sounds | Data::Picture,
        "scheduler"},
    // It carries out what the life of the world came to, by the scripts wherever they decide.
    {"life", Phase::Schedule, &LifeGame::Run, Data::Clock | Data::Devices,
        rules | Data::Bodies | Data::View | Data::Weather | Data::Picture, "scheduler"},
    // Whoever is told may call whatever a script can.
    {"life callbacks", Phase::Schedule, &LifeScript::Tell, Data::Clock | Data::Devices,
        rules | Data::Bodies | Data::View | Data::Weather | Data::Picture, "ambience"},

    {"physics", Phase::Physics, &run_physics, Data::Clock, Data::Bodies | Data::Objects | Data::Poses | Data::Sounds | Data::Picture},
    {"player's body", Phase::PostPhysics, &run_body, Data::Bodies, Data::Objects},
    {"movers", Phase::PostPhysics, &movers::update, Data::Clock | Data::Objects | Data::Bodies, Data::Objects | Data::Poses},
    {"debris", Phase::PostPhysics, &debris::update, Data::Clock | Data::Objects | Data::Bodies, Data::Poses | Data::Picture},
    // Its camera takes the place of the player's before anybody asks where the eye is.
    {"photo mode", Phase::Camera, &PhotoMode::Run, Data::Clock | Data::Devices | Data::Objects | Data::Poses | Data::Bodies,
        Data::View | Data::Weather | Data::Objects | Data::Windows | Data::Sounds | Data::Picture, "player"},
    {"surface contacts", Phase::Camera, &surface_fx::play, Data::Clock | Data::Weather | Data::Objects | Data::Bodies,
        Data::Minds | Data::Sounds | Data::Picture, "player"},
    {"bodies in the world", Phase::Camera, &presence::answer, Data::Clock | Data::Objects | Data::Poses | Data::View,
        Data::Weather | Data::Bodies | Data::Sounds | Data::Picture, "player"},

    {"level", Phase::Interface, &run_level, Data::Clock | Data::Devices,
        rules | Data::Bodies | Data::View | Data::Weather | Data::Tracers | Data::Picture},
    {"main menu", Phase::Interface, &run_main_menu, Data::Clock | Data::Devices, rules | Data::View | Data::Picture},
    {"game interface", Phase::Interface, &run_game_interface, Data::Clock | Data::Devices, rules},
    {"windows", Phase::Interface, [] { windows.Process(); }, Data::Clock | Data::Devices, rules},

    {"restrictors", Phase::Pose, &run_restrictors, Data::Clock | Data::Objects, Data::Minds},
    {"hands", Phase::Pose, &run_hands, Data::Clock | Data::Objects | Data::View, Data::Carried | Data::Poses},
    // The end of the clip that gives way is told to whoever waits for it, a script too.
    {"matches", Phase::Pose, &run_matches, Data::Clock | Data::Objects | Data::Poses, rules},
    {"carried", Phase::Pose, [] { carried.run(); }, Data::Clock | Data::Objects | Data::Poses, Data::Carried | Data::Sounds, "poses"},
    {"light fixtures", Phase::Pose, &LightFixture::update_all, Data::Clock | Data::Objects | Data::Carried | Data::View,
        Data::Poses | Data::Picture, "carried"},

    {"sight", Phase::Beside, &run_sight, Data::Clock | Data::Weather | Data::Objects | Data::Poses, Data::Minds},
    {"creatures", Phase::Beside, [] { creatures.run(); }, Data::Clock | Data::Objects | Data::Poses,
        Data::Carried | Data::Minds | Data::Sounds},
    {"bullets", Phase::Beside, &run_bullets, Data::Clock | Data::Weather | Data::Objects | Data::Poses,
        Data::Bullets | Data::Minds},
    {"level sounds", Phase::Beside, [] { level_sounds.run(); }, Data::Clock | Data::Objects | Data::Poses | Data::View,
        Data::Sounds},
    // An entity whose class is Lua's reads the state of its object by it.
    {"network", Phase::Beside, &run_network, Data::Clock | Data::Objects | Data::Minds, Data::Scripts | Data::Offline},

    {"events for mods", Phase::End, &ModEvents::Flush, Data::Clock | Data::Objects, rules},
    {"paths", Phase::End, [] { paths.deliver(Device.dwTimeGlobal); }, Data::Clock | Data::Objects, Data::Minds},
    {"air", Phase::End, &LevelAir::update, Data::Objects, Data::Minds, "paths"},
    {"surfaces", Phase::End, &LevelSurfaces::update, Data::Objects, Data::Minds, "paths"},
    {"roads", Phase::End, &LevelRoads::update, Data::Objects, Data::Minds, "paths"},
    {"scripts' memory", Phase::End, &run_script_memory, Data::Clock, rules | Data::Picture},
    {"frame bench", Phase::End, &da_opt_bench_frame, Data::Clock},
};

constexpr Overlap game_overlaps[]{
    {"picture", "creatures", Data::Carried,
        "the hands change what an item does; its place is computed once a frame from the same bones, a firearm's ahead of both"},
};
} // namespace
} // namespace GameFrame

namespace xrGame
{
xray::frame::Table FrameTable() { return {GameFrame::game_systems, GameFrame::game_overlaps}; }
} // namespace xrGame
