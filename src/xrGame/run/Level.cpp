#include "pch_script.h"
#include "xrEngine/FDemoRecord.h"
#include "alife/ai_trace.h"
#include "alife/game_sv_base.h"
#include "xrCore/Prof.h"
#include "xrCore/Tuning.h"
#include "object/frame_systems.h"
#include "level/xms_level_dress.h"
#include "xrEngine/FDemoPlay.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
#include "object/ParticlesObject.h"
#include "object/Level.h"
#include "level/voxel_terrain_game.h"
#include "level/crowd_level.h"
#include "level/small_animals.h"
#include "run/life_far.h"
#include "run/SceneMarks.h"
#include "script/effects_script.h"
#include "level/level_air.h"
#include "level/level_roads.h"
#include "level/level_surfaces.h"
#include "object/script_game_object.h"
#include "level/da_shells.h"
#include "object/debris.h"
#include "object/gore.h"
#include "item/da_gamepad_feedback.h"
#include "interface/HUDManager.h"
#include "alife/xrServer.h"
#include "object/game_cl_base.h"
#include "base/ai_space.h"
#include "alife/alife_simulator.h"
#include "alife/alife_time_manager.h"
#include "level/GametaskManager.h"
#include "level/Level_Bullet_Manager.h"
#include "xrScriptEngine/script_process.hpp"
#include "xrScriptEngine/script_engine.hpp"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "base/date_time.h"
#include "level/space_restriction_manager.h"
#include "object/seniority_hierarchy_holder.h"
#include "object/client_spawn_manager.h"
#include "level/spawner.h"
#include "xrAICore/Navigation/level_graph.h"
#include "base/mt_config.h"
#include "level/map_manager.h"
#include "xrEngine/camera/CameraRig.h"
#include "level/level_sounds.h"
#include "xrEngine/XR_IOConsole.h"
#include "item/player_hud.h"
#include "xrInterface/Views/Lessons/UIGameTutorial.h"
#include "interface/MapSpotsFile.h"
#include "xrPhysics/IPHWorld.h"
#include "xrPhysics/PHCommander.h"
#include "xrPhysics/console_vars.h"
#include "xrEngine/GameFont.h"
#include "xrCore/Debug/CrashReport.h"
#include "alife/alife_simulator_base.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "object/script_binder.h"
#include "object/Screen.h"
#include "xrEngine/Accessibility.h"
#include "xrEngine/env/Weather.h"
#include "xrEngine/Frame/WorkQueue.h"
#include "xrEngine/xr_object_list.h"
#include "base/xrMessages.h"

extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

namespace
{
struct DemoPlay
{
    float speed;

    void Read(const Tuning::Section& in) { in(speed, "speed"); }
};
const Tuning::Table<DemoPlay> g_demo_play{"engine_demo_play"};
} // namespace

CLevel::CLevel()
{
    Objects.o_farewell(&CScriptBinder::tell_of_farewells);
    eDemoPlay = Engine.Event.Handler_Attach("LEVEL:PlayDEMO", this);
    eEntitySpawn = Engine.Event.Handler_Attach("LEVEL:spawn", this);
    m_pBulletManager = xr_new<CBulletManager>();
    m_gore = xr_make_unique<gore::Scene>();
    m_map_manager = xr_new<CMapManager>();
    m_map_spots = xr_new<MapSpotsFile>(*m_map_manager);
    m_game_task_manager = xr_new<CGameTaskManager>();
    m_seniority_hierarchy_holder = xr_new<CSeniorityHierarchyHolder>();
    m_level_sound_manager = xr_new<CLevelSoundManager>();
    m_space_restriction_manager = xr_new<CSpaceRestrictionManager>();
    m_client_spawn_manager = xr_new<CClientSpawnManager>();
    m_spawner = xr_new<Spawner>(*this);
    m_ph_commander = xr_new<CPHCommander>();
    m_ph_commander_scripts = xr_new<CPHCommander>();
    pHUD = xr_new<CHUDManager>();
    g_player_hud = xr_new<player_hud>();
    g_player_hud->load_default();
}

CLevel::~CLevel()
{
    GEnv.Sound->drop_states();
    g_scene_hud_fov = 0.f;
    AiTrace::on_level_unload();
    VoxelGame::OnLevelUnload();
    LevelAir::unload();
    LevelSurfaces::unload();
    LevelRoads::unload();
    GamepadFeel::Rest();
    xr_delete(g_player_hud);
    xr_delete(pHUD);
    Msg("- Destroying level");
    Engine.Event.Handler_Detach(eEntitySpawn, this);
    Engine.Event.Handler_Detach(eDemoPlay, this);
    if (physics_world())
    {
        destroy_physics_world();
    }
    // destroy PSs
    for (auto& ps : m_StaticParticles)
        CParticlesObject::Destroy(ps);
    m_StaticParticles.clear();
    xr_delete(m_ModuleDress);
    m_SmallAnimals.reset();
    m_scene_marks.reset();
    // Unload sounds
    // unload prefetched sounds
    sound_registry.clear();
    // unload static sounds
    for (auto& sound : static_Sounds)
    {
        sound->destroy();
        xr_delete(sound);
    }
    static_Sounds.clear();
    xr_delete(m_level_sound_manager);
    xr_delete(m_space_restriction_manager);
    xr_delete(m_seniority_hierarchy_holder);
    xr_delete(m_client_spawn_manager);
    xr_delete(m_spawner);
    GEnv.ScriptEngine->remove_script_process(ScriptProcessor::Level);
    xr_delete(game);
    xr_delete(m_pBulletManager);
    xr_delete(m_ph_commander);
    xr_delete(m_ph_commander_scripts);
    ai().unload();
    xr_delete(m_map_spots);
    xr_delete(m_map_manager);
    delete_data(m_game_task_manager);
    if (g_tutorial && g_tutorial->m_pStoredInputReceiver == this)
        g_tutorial->m_pStoredInputReceiver = nullptr;
    if (g_tutorial2 && g_tutorial2->m_pStoredInputReceiver == this)
        g_tutorial2->m_pStoredInputReceiver = nullptr;
    CScriptGameObject::ReleaseRetired(true);
    da_shells::level_unload();
    debris::level_unload();
}

void CLevel::PrefetchSound(LPCSTR name)
{
    // preprocess sound name
    string_path tmp;
    xr_strcpy(tmp, name);
    xr_strlwr(tmp);
    if (strext(tmp))
        *strext(tmp) = 0;
    shared_str snd_name = tmp;
    // find in registry
    auto it = sound_registry.find(snd_name);
    // if find failed - preload sound
    if (it == sound_registry.end())
        sound_registry[snd_name].create(snd_name.c_str(), st_Effect, sg_SourceType);
}

void CLevel::SetAmbientVolume(float volume)
{
    if (m_level_sound_manager)
        m_level_sound_manager->SetVolume(volume);
}

void CLevel::cl_Process_Event(const GameEvent& event)
{
    IGameObject* O = Objects.net_Find(event.dest);
    if (!O)
    {
        return;
    }
    CGameObject* GO = smart_cast<CGameObject*>(O);
    if (!GO)
    {
        Msg("! ERROR: c_EVENT[%d] : non-game-object", event.dest);
        return;
    }
    GO->OnEvent(event);
}

void CLevel::OnTerrainChanged(const Fbox& box) { VoxelGame::OnChanged(box); }

void CLevel::OnSoundMade(const u32 type, const Fvector& place, const float range, const IGameObject* owner)
{
    if (m_SmallAnimals)
        m_SmallAnimals->Hear(type, place, range);
    if (g_accessibility.sounds)
        screen::mark_sound(type, place, range, owner);
}

void CLevel::OnFrame()
{
    CScriptGameObject::ReleaseRetired(false);
    AiTrace::on_frame();

    Fvector temp_vector;
    m_feel_deny.feel_touch_update(temp_vector, 0.f);
    psDeviceFlags.set(rsDisableObjectsAsCrows, false);
    // commit events from bullet manager from prev-frame
    {
        const Prof::Zone zone("bullets: hits");
        stats.BulletManagerCommit.Begin();
        BulletManager().CommitEvents();
        stats.BulletManagerCommit.End();
    }
    // What the scripts made since the last frame is in order before the level hears of it.
    if (const game_sv_GameState* const world = Server ? Server->GetGameState() : nullptr; world && world->has_simulator())
        world->alife().settle_items();
    {
        const Prof::Zone zone("server messages");
        stats.ClientRecv.Begin();
        ClientReceive();
        stats.ClientRecv.End();
    }
    {
        const Prof::Zone zone("map");
        MapManager().Update();
    }
    if (Device.dwPrecacheFrame == 0)
    {
        const Prof::Zone zone("tasks of the player");
        GameTaskManager().UpdateTasks();
    }
    // Inherited update
    inherited::OnFrame();
    VoxelGame::OnFrame();
    EffectsScript::Update();
    CrowdLevel::TellBodies();
    if (m_SmallAnimals)
        m_SmallAnimals->Update();
    if (m_scene_marks)
        m_scene_marks->Update();
    FarLifeGame::Tell();
    env::services().weather.SetClock(GetEnvironmentGameDayTimeSec(), game->GetGameTimeFactor());
}

void CLevel::OnViewed()
{
    inherited::OnViewed();
    {
        const Prof::Zone zone("level scripts");
        if (Server && !Device.Paused())
            Server->Update();
        GEnv.ScriptEngine->script_process(ScriptProcessor::Level)->update();
    }
    {
        const Prof::Zone zone("physics commands");
        m_ph_commander->update();
        m_ph_commander_scripts->update();
    }
    {
        const Prof::Zone zone("bullets: tracers");
        stats.BulletManagerCommit.Begin();
        BulletManager().CommitRenderSet();
        stats.BulletManagerCommit.End();
    }
    // after the objects: the shots of this frame are in, and the camera is where this frame draws it
    da_shells::update();
    // update static sounds
    if (g_mt_config.test(mtLevelSounds))
    {
        R_ASSERT(m_level_sound_manager);
        GameFrame::level_sounds.add<&CLevelSoundManager::Update>(m_level_sound_manager);
    }
    else
        m_level_sound_manager->Update();

    if (m_ModuleDress)
        m_ModuleDress->Update();
    CrashReporter::SamplePerformance(Device.GetStats().fFPS,
        Device.fTimeDeltaReal * 1000.f, Device.GetStats().RenderTotal.result);
}

int psLUA_GCTIMEOUT = 1000;

u32 ps_lua_gc_method = 1;

void CLevel::script_gc()
{
    const Prof::Zone zone("scripts' memory");
    AIStats.LuaGC.Begin();

    switch (ps_lua_gc_method)
    {
    case 0:
        break;

    case 2:
        if (lua_gc(GEnv.ScriptEngine->lua(), LUA_GCTIMEOUT, psLUA_GCTIMEOUT) >= 0)
            break;
        // LUA_GCTIMEOUT is unsupported, fallback to LUA_GCSTEP
        [[fallthrough]];

    default:
        ps_lua_gc_method = 1;

    case 1:
        Device.spare_time.use(GEnv.ScriptEngine->pace_garbage_collector(Device.spare_time.microseconds()));
        break;
    }

    AIStats.LuaGC.End();
}

void CLevel::OnRender()
{
    GEnv.Render->BeforeWorldRender();	//--#SM+#-- +SecondVP+

    inherited::OnRender();
    if (!game)
        return;
    BulletManager().Render();

    HUD().RenderUI();
}

void CLevel::OnEvent(EVENT E, u64 P1, u64 /**P2**/)
{
    if (E == eEntitySpawn)
    {
        char Name[128];
        Name[0] = 0;
        scan(LPCSTR(P1), Name);
        Level().g_cl_Spawn(Name, 0xff, M_SPAWN_OBJECT_LOCAL, Fvector().set(0, 0, 0));
    }
    else if (E == eDemoPlay && P1)
    {
        char* name = (char*)P1;
        string_path RealName;
        xr_strcpy(RealName, name);
        xr_strcat(RealName, ".xrdemo");
        Cameras().AddCamEffector(xr_new<CDemoPlay>(RealName, g_demo_play->speed, 0));
    }
}

void CLevel::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    inherited::DumpStatistics(font, alert);
    stats.FrameEnd();
    font.OutNext("Client:");
    font.OutNext("- receive:    %2.2fms, %d", stats.ClientRecv.result, stats.ClientRecv.count);
    font.OutNext("- states:     %2.2fms, %d", stats.States.result, stats.States.count);
    font.OutNext("- bmcommit:   %2.2fms, %d", stats.BulletManagerCommit.result, stats.BulletManagerCommit.count);
    stats.FrameStart();
    if (Server)
        Server->DumpStatistics(font, alert);
    AIStats.FrameEnd();
    font.OutNext("AI think:     %2.2fms, %d", AIStats.Think.result, AIStats.Think.count);
    font.OutNext("- range:      %2.2fms, %d", AIStats.Range.result, AIStats.Range.count);
    font.OutNext("- path:       %2.2fms, %d", AIStats.Path.result, AIStats.Path.count);
    font.OutNext("- node:       %2.2fms, %d", AIStats.Node.result, AIStats.Node.count);
    font.OutNext("AI vision:    %2.2fms, %d", AIStats.Vis.result, AIStats.Vis.count);
    font.OutNext("- query:      %2.2fms", AIStats.VisQuery.result);
    font.OutNext("- rayCast:    %2.2fms", AIStats.VisRayTests.result);
    font.OutNext("LUA GC:       %d Kb, %2.2fms", lua_gc(GEnv.ScriptEngine->lua(), LUA_GCCOUNT, 0), AIStats.LuaGC.result);
    AIStats.FrameStart();
}

ALife::_TIME_ID CLevel::GetStartGameTime() { return (game->GetStartGameTime()); }

ALife::_TIME_ID CLevel::GetGameTime() { return (game->GetGameTime()); }

ALife::_TIME_ID CLevel::GetEnvironmentGameTime() const
{
    if (game)
        return game->GetGameTime();
    // (While the level loads the client's game is not there yet: the simulation's clock is.)
    return ai().get_alife() && ai().alife().initialized() ? ai().alife().time_manager().game_time() : 0;
}

u32 CLevel::GetGameDayTimeMS() { return (u32(s64(GetGameTime() % (24 * 60 * 60 * 1000)))); }

float CLevel::GetEnvironmentGameDayTimeSec() const
{
    return (float(s64(GetEnvironmentGameTime() % (24 * 60 * 60 * 1000))) / 1000.f);
}

float CLevel::GetGameTimeFactor()
{
    return game->GetGameTimeFactor();
}

void CLevel::SetGameTimeFactor(const float fTimeFactor)
{
    game->SetGameTimeFactor(fTimeFactor);
}

float CLevel::GetEnvironmentTimeFactor() const
{
    if (!game)
        return 0.0f;
    return game->GetGameTimeFactor();
}

void CLevel::SetEnvironmentTimeFactor(const float fTimeFactor)
{
    if (!game)
        return;
    game->SetGameTimeFactor(fTimeFactor);
}

void CLevel::SetEnvironmentGameTimeFactor(u64 const& GameTime, float const& fTimeFactor)
{
    if (!game)
        return;
    game->SetGameTimeFactor(GameTime, fTimeFactor);
}

IPlayedLevel* played_level() { return static_cast<CLevel*>(g_pGameLevel); }

void CLevel::Hear(const GameEvent& event) { m_messages.Push(event); }
void CLevel::Hear(const SpawnNotice& spawn) { m_messages.Push(spawn); }
void CLevel::Hear(const LevelRestart& restart) { m_messages.Push(restart); }

void CLevel::ForgetMarksOf(const u16 object_id) { MapManager().RemoveMapLocationByObjectID(object_id); }

void CLevel::OnAlifeSimulatorUnLoaded()
{
    MapManager().ResetStorage();
    GameTaskManager().ResetStorage();
}

void CLevel::OnAlifeSimulatorLoaded()
{
    MapManager().ResetStorage();
    GameTaskManager().ResetStorage();
}
