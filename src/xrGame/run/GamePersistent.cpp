#include "pch_script.h"
#include "level/GamePersistent.h"
#include "interface/xms_menu_world.h"
#include "base/mod_weather.h"
#include "xrCore/FMesh.hpp"
#include "xrCore/Debug/CrashReport.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/Start/StartupProfile.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "Include/xrRender/Kinematics.h"
#include "interface/MainMenu.h"
#include "interface/sources/Sources.h"
#include "xrUICore/Cursor/UICursor.h"
#include "object/Level.h"
#include "object/ParticlesObject.h"
#include "creature/stalker_animation_data_storage.h"
#include "creature/stalker_velocity_holder.h"

#include "player/Actor.h"

#include "xrUICore/XML/UITextureMaster.h"

#include "object/seats/Seat.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/xrServer_Object_Base.h"
#include "xrInterface/Views/Lessons/UIGameTutorial.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/PerformanceAlert.hpp"
#include "xrSound/MaterialSounds.h"
#include "xrEngine/xr_input.h"
#include "xrInterface/Views/Menu/UILoadingScreen.h"
#include "alife/alife_storage_manager.h"
#include "alife/saved_game_wrapper.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_ioc_cmd.h"

#include "xrPhysics/IPHWorld.h"
#include "player/da_pda3d.h"

#include "creature/CustomMonster.h"

#include "xrEngine/xr_level_controller.h"
#include "level/Actor_Flags.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "Include/xrAPI/IPerformanceAlert.hpp"
#include "object/seats/SeatOccupant.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/env/Weather.h"
#include "xrEngine/env/WeatherKeys.h"
#include "xrEngine/env/Wind.h"
#include "xrEngine/Environment.h"
#include "xrEngine/gametype_chooser.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_debug.h"
#include "item/player_hud_tune.h"

namespace
{
struct AmbienceRules
{
    float indoors_below, sound_height, blast_radius, blast_strength;

    void Read(const Tuning::Section& in)
    {
        in(indoors_below, "indoors_below");
        in(sound_height, "sound_height");
        in(blast_radius, "blast_radius");
        in(blast_strength, "blast_strength");
    }
};
const Tuning::Table<AmbienceRules> g_ambience{"engine_ambience"};

struct FocusRules
{
    float near_blur_time, scope_most;

    void Read(const Tuning::Section& in)
    {
        in(near_blur_time, "near_blur_time", EPS);
        in(scope_most, "scope_most", 0.f);
    }
};
const Tuning::Table<FocusRules> g_focus_rules{"engine_depth_of_field"};

struct PauseRules
{
    float flight_step;

    void Read(const Tuning::Section& in) { in(flight_step, "flight_step"); }
};
const Tuning::Table<PauseRules> g_pause_rules{"engine_pause"};
} // namespace

CGamePersistent::CGamePersistent() : m_hudTuner(xr_make_unique<CHudTuner>())
{
    m_game_params.m_e_game_type = eGameIDNoGame;

    m_intro_event = MakeDelegate<&CGamePersistent::start_logo_intro>(this);

    if ((nullptr != strstr(Core.Params, "-demomode ")))
    {
        string256 fname;
        cpcstr name = strstr(Core.Params, "-demomode ") + 10;
        scan(name, fname);
        R_ASSERT2(fname[0], "Missing filename for 'demomode'");
        Msg("- playing in demo mode '%s'", fname);
        pDemoFile = FS.r_open(fname);
        eDemoStart = Engine.Event.Handler_Attach("GAME:demo", this);
    }

    eQuickLoad = Engine.Event.Handler_Attach("Game:QuickLoad", this);
    const Fvector3* DofValue = Console->GetFVectorPtr("r2_dof");
    SetBaseDof(*DofValue);
}

bool CGamePersistent::IsTuningHud() const { return m_hudTuner->is_active(); }

CGamePersistent::~CGamePersistent()
{
    FS.r_close(pDemoFile);
    Engine.Event.Handler_Detach(eDemoStart, this);
    Engine.Event.Handler_Detach(eQuickLoad, this);
}

IGame_Level* CGamePersistent::CreateLevel()
{
    // the renderer draws one world: the main menu's goes before a game's is made
    XmsMenuWorld::Hide();
    // its music goes on under the loading that has taken it over and ends with it
    GEnv.Sound->stop_music(MainMenu());
    return xr_new<CLevel>();
}

void CGamePersistent::DestroyLevel(IGame_Level*& lvl)
{
    xr_delete(lvl);
}

void CGamePersistent::PreStart(LPCSTR op)
{
    inherited::PreStart(op);
}

extern void clean_game_globals();
extern void init_game_globals();

void CGamePersistent::OnAppStart()
{
    // load game materials
    GMLib.Load(); // XXX: not ready to be loaded in parallel. Crashes on Linux, rare crashes on Windows and bugs with water became mercury on Windows.
    material_sounds.Load(GMLib);
    StartupProfileCheckpoint("the materials");

    // init game globals
    const TaskHandle initializeGlobals = TaskScheduler->AddTask("game globals", init_game_globals);

    GEnv.UI = xr_new<UICore>();
    GEnv.UI->Focus().RegisterDebuggable();
    sources::attach_tutorials();
    m_pMainMenu = xr_new<CMainMenu>();
    m_pLoadingScreen = xr_new<UILoadingScreen>();
    StartupProfileCheckpoint("the interface and the main menu");

    inherited::OnAppStart();
    StartupProfileCheckpoint("the weather");

    TaskScheduler->Wait(initializeGlobals);
    StartupProfileCheckpoint("the game's globals");

    // What a save that was cut off has left is put right before anyone looks for one.
    CSavedGameWrapper::settle_all();
}

void CGamePersistent::OnAppEnd()
{
    if (m_pMainMenu->IsActive())
        m_pMainMenu->Activate(false);

    xr_delete(m_pLoadingScreen);
    xr_delete(m_pMainMenu);

    inherited::OnAppEnd();

    clean_game_globals();

    xr_delete(GEnv.UI);

    material_sounds.Unload();
    GMLib.Unload();
}

void CGamePersistent::Start(LPCSTR op) { inherited::Start(op); }
void CGamePersistent::Disconnect()
{
    // destroy ambient particles
    CParticlesObject::Destroy(ambient_particles);
    XmsMenuWorld::OnDisconnect();

    inherited::Disconnect();
    // stop all played emitters
    GEnv.Sound->stop_emitters();
    m_game_params.m_e_game_type = eGameIDNoGame;
}

void CGamePersistent::OnGameStart()
{
    inherited::OnGameStart();
    UpdateGameType();
}

void CGamePersistent::UpdateGameType()
{
    inherited::UpdateGameType();

    m_game_params.m_e_game_type = xr_strcmp(m_game_params.m_game_type, "single") ? eGameIDNoGame : eGameIDSingle;
}

void CGamePersistent::OnGameEnd()
{
    inherited::OnGameEnd();

    xr_delete(g_stalker_animation_data_storage);
    xr_delete(g_stalker_velocity_holder);
}

void CGamePersistent::WeathersUpdate()
{
    if (g_pGameLevel)
    {
        const bool indoor = env::services().GetRainVolume() < g_ambience->indoors_below;

        if (CEnvAmbient* env_amb = env::services().weather.now.env_ambient)
        {
            CEnvAmbient::SSndChannelVec& vec = env_amb->get_snd_channels();

            auto I = vec.cbegin();
            const auto E = vec.cend();

            for (size_t idx = 0; I != E; ++I, ++idx)
            {
                CEnvAmbient::SSndChannel& ch = **I;

                if (ambient_sound_next_time[idx] == 0) // first
                {
                    ambient_sound_next_time[idx] = Device.dwTimeGlobal + ch.get_rnd_sound_first_time();
                }
                else if (Device.dwTimeGlobal > ambient_sound_next_time[idx])
                {
                    ref_sound& snd = ch.get_rnd_sound();

                    Fvector pos;
                    const float angle = ::Random.randF(PI_MUL_2);
                    pos.x = _cos(angle);
                    pos.y = 0;
                    pos.z = _sin(angle);
                    pos.normalize().mul(ch.get_rnd_sound_dist()).add(Device.vCameraPosition);
                    pos.y += g_ambience->sound_height;
                    snd.play_at_pos(nullptr, pos, sm_OpenAir);

                    VERIFY(snd._handle());
                    const u32 _length_ms = iFloor(snd.get_length_sec() * 1000.0f);
                    ambient_sound_next_time[idx] = Device.dwTimeGlobal + _length_ms + ch.get_rnd_sound_time();
                }
            }

            // start effect
            if (!indoor && (nullptr == ambient_particles) && Device.dwTimeGlobal > ambient_effect_next_time)
            {
                if (CEnvAmbient::SEffect* eff = env_amb->get_rnd_effect(); eff)
                {
                    env::services().wind.SetGustRate(eff->wind_gust_factor);
                    ambient_effect_next_time = Device.dwTimeGlobal + env_amb->get_rnd_effect_time();
                    ambient_effect_stop_time = Device.dwTimeGlobal + eff->life_time;
                    ambient_particles = CParticlesObject::Create(eff->particles.c_str(), FALSE, false);
                    Fvector pos;
                    pos.add(Device.vCameraPosition, eff->offset);
                    ambient_particles->play_at_pos(pos);
                    if (eff->sound._handle())
                        eff->sound.play_at_pos(nullptr, pos, sm_OpenAir);

                    // An effect that blows: a ring over the plants from where it goes off, and air that moves its way
                    // while it lasts.
                    if (eff->wind_blast_strength > 0.f)
                    {
                        env::services().wind.Impulse(pos, g_ambience->blast_radius, g_ambience->blast_strength);

                        env::WindSurge surge;
                        surge.strength = eff->wind_blast_strength;
                        surge.direction = eff->wind_blast_direction;
                        surge.rise = eff->wind_blast_in_time;
                        surge.hold = std::max(float(eff->life_time) * 0.001f - eff->wind_blast_in_time, 0.f);
                        surge.fall = eff->wind_blast_out_time;
                        env::services().wind.Surge(surge);
                    }
                }
            }
        }

        // stop if time exceed or indoor
        if (indoor || Device.dwTimeGlobal >= ambient_effect_stop_time)
        {
            if (ambient_particles)
                ambient_particles->Stop();

            env::services().wind.SetGustRate(0.f);
        }

        // if particles not playing - destroy
        if (ambient_particles && !ambient_particles->IsPlaying())
            CParticlesObject::Destroy(ambient_particles);
    }
}

bool allow_intro()
{
    if ((nullptr != strstr(Core.Params, "-nointro")))
        return false;

    return true;
}

bool allow_game_intro()
{
    return !strstr(Core.Params, "-nogameintro");
}

void CGamePersistent::start_logo_intro()
{
    const bool notLoadingLevel = xr_strlen(m_game_params.m_game_or_spawn) == 0 && g_pGameLevel == nullptr;
    if (!allow_intro())
    {
        m_intro_event = nullptr;
        if (notLoadingLevel)
            m_pMainMenu->Activate(true);
        return;
    }

    if (Device.dwPrecacheFrame == 0)
    {
        m_intro_event = nullptr;
        if (notLoadingLevel)
        {
            VERIFY(!m_intro);
            m_intro = xr_new<CUISequencer>();
            m_intro->m_on_destroy_event = MakeDelegate<&CGamePersistent::update_logo_intro>(this);
            m_intro->Start("intro_logo");
        }
    }
}

void CGamePersistent::update_logo_intro()
{
    xr_delete(m_intro);
    m_pMainMenu->Activate(true);
}

extern int g_auto_continue_on_load;
void CGamePersistent::game_loaded()
{
    const bool canContinueSinglePlayer = g_pGameLevel && g_pGameLevel->bReady &&
        load_screen_renderer.NeedsUserInput();
    const bool waitForInput = canContinueSinglePlayer && !g_auto_continue_on_load;
    const u32 finalPrecacheFrame = waitForInput ? 2u : 0u;
    if (Device.dwPrecacheFrame > finalPrecacheFrame)
        return;

    m_intro_event = nullptr;
    if (!canContinueSinglePlayer)
        return;

    Msg("* Loading continuation: %s", g_auto_continue_on_load ? "automatic" : "waiting for input");
    if (g_auto_continue_on_load)
    {
        update_game_loaded();
        return;
    }

    VERIFY(!m_intro);
    m_intro = xr_new<CUISequencer>();
    m_intro->m_on_destroy_event = MakeDelegate<&CGamePersistent::update_game_loaded>(this);
    if (!m_intro->Start("game_loaded"))
        m_intro->Destroy();
}

void CGamePersistent::update_game_loaded()
{
    xr_delete(m_intro);
    load_screen_renderer.Stop();
    start_game_intro();
}

void CGamePersistent::start_game_intro()
{
    if (!allow_game_intro())
    {
        return;
    }

    if (g_pGameLevel && g_pGameLevel->bReady && Device.dwPrecacheFrame <= 2)
    {
        if (0 == xr_stricmp(m_game_params.m_new_or_load, "new"))
        {
            VERIFY(!m_intro);
            Log("intro_start intro_game");
            m_intro = xr_new<CUISequencer>();
            m_intro->m_on_destroy_event = MakeDelegate<&CGamePersistent::update_game_intro>(this);
            m_intro->Start("intro_game");
        }
    }
}

void CGamePersistent::update_game_intro()
{
    xr_delete(m_intro);
}

extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

void CGamePersistent::OnFrame()
{
    CALifeStorageManager::process_saves();
    CrashReporter::GetSession();

    const bool canPrepareLoadContinuation = g_pGameLevel && g_pGameLevel->bReady &&
        load_screen_renderer.NeedsUserInput();
    if (canPrepareLoadContinuation && Device.dwPrecacheFrame <= 5 && m_intro_event.empty() && !m_intro)
    {
        LoadTitle();
        m_intro_event = MakeDelegate<&CGamePersistent::game_loaded>(this);
    }

    if (g_tutorial2)
    {
        g_tutorial2->Destroy();
        xr_delete(g_tutorial2);
    }

    if (g_tutorial && !g_tutorial->IsActive())
    {
        xr_delete(g_tutorial);
    }
    if (0 == Device.dwFrame % 200)
        CUITextureMaster::FreeCachedShaders();

    if (!m_intro_event.empty())
        m_intro_event();
    else if (!m_intro)
    {
        if (Device.dwPrecacheFrame == 0)
            load_screen_renderer.Stop();
    }
    if (!m_pMainMenu->IsActive())
        m_pMainMenu->DestroyInternal(false);

    if (!g_pGameLevel)
    {
        // A level under the main menu lives without a game: its weather, its effects, its motions.
        if (XmsMenuWorld::Shown())
            inherited::OnFrame();
        return;
    }
    if (!g_pGameLevel->bReady)
        return;

    if (Device.Paused())
    {
        if (Level().CurrentViewEntity())
        {
            if (!g_actor || (g_actor->ID() != Level().CurrentViewEntity()->ID()))
            {
                CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(Level().CurrentViewEntity());
                if (custom_monster)
                    custom_monster->UpdateCamera();
            }
            else
            {
                CCameraBase* C = nullptr;
                if (g_actor)
                {
                    if (const Seat* const seat = Actor()->sitting().seat())
                        C = &seat->camera();
                    else
                        C = Actor()->cam_Active();

                    Actor()->see_through(*C);

                    if (psActorFlags.test(AF_NO_CLIP))
                    {
                        // The flight has a time of its own; for all else the frame stays a paused one.
                        const u32 frame_ms = std::exchange(Device.dwTimeDelta, 0u);
                        const float frame_seconds = std::exchange(Device.fTimeDelta, g_pause_rules->flight_step);
                        Actor()->shedule_Update(0);
                        Actor()->UpdateCL();

                        CSE_Abstract* e = Level().Server->ID_to_entity(Actor()->ID());
                        VERIFY(e);
                        CSE_ALifeCreatureActor* s_actor = smart_cast<CSE_ALifeCreatureActor*>(e);
                        VERIFY(s_actor);
                        xr_vector<u16>::iterator it = s_actor->children.begin();
                        for (; it != s_actor->children.end(); ++it)
                        {
                            IGameObject* obj = Level().Objects.net_Find(*it);
                            if (obj && Engine.Sheduler.Registered(obj))
                            {
                                obj->shedule_Update(0);
                                obj->UpdateCL();
                            }
                        }
                        Device.dwTimeDelta = frame_ms;
                        Device.fTimeDelta = frame_seconds;
                    }
                }
            }
        }
    }
    inherited::OnFrame();
    ModWeather::Watch();
}

void CGamePersistent::UpdateAmbience()
{
    if (!Device.Paused())
        WeathersUpdate();

    if (pDemoFile)
    {
        if (Device.dwTimeGlobal > uTime2Change)
        {
            // Change level + play demo
            if (pDemoFile->elapsed() < 3)
                pDemoFile->seek(0); // cycle

            // Read params
            string512 params;
            pDemoFile->r_string(params, sizeof(params));
            string256 o_server, o_client, o_demo;
            u32 o_time;
            scan(params, until(",", o_server), ',', until(",", o_client), ',', until(",", o_demo), ',', o_time);

            // Start _new level + demo
            Engine.Event.Defer("KERNEL:disconnect");
            Engine.Event.Defer("KERNEL:start", size_t(xr_strdup(_Trim(o_server))), size_t(xr_strdup(_Trim(o_client))));
            Engine.Event.Defer("GAME:demo", size_t(xr_strdup(_Trim(o_demo))), u64(o_time));
            uTime2Change = 0xffffffff; // Block changer until Event received
        }
    }

    UpdateDof();
}

#include "alife/game_sv_base.h"
#include "alife/xrServer.h"
#include "interface/GameUI.h"
#include "xrInterface/Model/Hud.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "level/ground_water_game.h"
#include "level/voxel_terrain_game.h"

void CGamePersistent::OnEvent(EVENT E, u64 P1, u64 P2)
{
    if (E == eQuickLoad)
    {
        CALifeStorageManager::wait_for_pending_saves();

        if (Device.Paused())
            Device.Resume();

        if (CurrentGameUI())
        {
            CurrentGameUI()->HideShownDialogs();
            ui::hud().ForgetSeen();
            CurrentGameUI()->GetPdaMenu().Reset();
        }

        if (g_tutorial)
            g_tutorial->Stop();

        if (g_tutorial2)
            g_tutorial2->Stop();

        pstr saved_name = (pstr)(P1);

        Level().remove_objects();
        Level().Server->GetGameState()->restart_simulator(saved_name);
        VoxelGame::OnLevelLoaded();
        GroundGame::OnLevelLoaded();
        xr_free(saved_name);
        return;
    }
    if (E == eDemoStart)
    {
        string256 cmd;
        pstr demo = pstr(P1);
        xr_sprintf(cmd, "demo_play %s", demo);
        Console->Execute(cmd);
        xr_free(demo);
        uTime2Change = Device.TimerAsync() + u32(P2) * 1000;
        return;
    }
    inherited::OnEvent(E, P1, P2);
}

void CGamePersistent::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    IGame_Persistent::DumpStatistics(font, alert);
    if (physics_world())
        physics_world()->DumpStatistics(font, alert, Device.GetStats().EngineTotal.result);
}

void CGamePersistent::OnAppActivate()
{
    if (psDeviceFlags.test(rsAlwaysActive))
        return;

    Device.Pause(false, true, true, CRenderDevice::OutOfFocus);
}

void CGamePersistent::OnAppDeactivate()
{
    if (psDeviceFlags.test(rsAlwaysActive))
        return;

    Device.Pause(true, true, true, CRenderDevice::OutOfFocus);
}

bool CGamePersistent::OnRenderPPUI_query()
{
    return MainMenu()->OnRenderPPUI_query();
    // enable PP or not
}

void CGamePersistent::OnRenderPPUI_main()
{
    // always
    MainMenu()->OnRenderPPUI_main();
}

void CGamePersistent::OnRenderPPUI_PP() { MainMenu()->OnRenderPPUI_PP(); }

void CGamePersistent::SetPickableEffectorDOF(bool bSet)
{
    m_bPickableDOF = bSet;
    if (!bSet)
        RestoreEffectorDOF();
}

void CGamePersistent::GetCurrentDof(Fvector3& dof)
{
    dof = m_dof[1];
    if (m_nearBlur < 1.f)
        dof.x = dof.y - (dof.y - dof.x) / std::max(m_nearBlur, 0.001f);
}
void CGamePersistent::SetBaseDof(const Fvector3& dof) { m_dof[0] = m_dof[1] = m_dof[2] = m_dof[3] = dof; }
float CGamePersistent::GetScopeDofRadius() { return m_scopeDofRadius; }
void CGamePersistent::SetScopeDofRadius(float radius)
{
    m_scopeDofRadius = std::clamp(radius, 0.f, g_focus_rules->scope_most);
}
void CGamePersistent::SetEffectorDOF(const Fvector& needed_dof)
{
    if (m_bPickableDOF)
        return;
    m_dof[0] = needed_dof;
    m_dof[2] = m_dof[1]; // current
}

void CGamePersistent::RestoreEffectorDOF() { SetEffectorDOF(m_dof[3]); }
#include "interface/HUDManager.h"

//	m_dof		[4];	// 0-dest 1-current 2-from 3-original
void CGamePersistent::UpdateDof()
{
    static CCC_Integer* pickableCommand{};
    static CCC_Float* transitionTimeCommand{};
    static CCC_Integer* diffNearCommand{};
    static CCC_Integer* diffFarCommand{};

    // Cache the renderer-owned commands without linking xrGame to a concrete renderer DLL.
    if (!pickableCommand)
        pickableCommand = smart_cast<CCC_Integer*>(Console->GetCommand("r2_dof_pickable"));
    if (!transitionTimeCommand)
        transitionTimeCommand = smart_cast<CCC_Float*>(Console->GetCommand("r2_dof_time"));
    if (!diffNearCommand)
        diffNearCommand = smart_cast<CCC_Integer*>(Console->GetCommand("r2_dof_diff_near"));
    if (!diffFarCommand)
        diffFarCommand = smart_cast<CCC_Integer*>(Console->GetCommand("r2_dof_diff_far"));
    if (!pickableCommand || !transitionTimeCommand || !diffNearCommand || !diffFarCommand)
        return;

    m_bPickableDOF = pickableCommand->GetValue() != 0;

    const float nearBlurStep = Device.fTimeDelta / g_focus_rules->near_blur_time;
    m_nearBlur = std::clamp(m_nearBlur + (da_pda3d::presenter_active() ? -nearBlurStep : nearBlurStep), 0.f, 1.f);

    if (m_bPickableDOF)
    {
        Fvector pick_dof;
        pick_dof.y = HUD().GetCurrentRayQuery().range;
        pick_dof.x = pick_dof.y + static_cast<float>(diffNearCommand->GetValue());
        pick_dof.z = pick_dof.y + static_cast<float>(diffFarCommand->GetValue());
        m_dof[0] = pick_dof;
        m_dof[2] = m_dof[1]; // current
    }
    if (m_dof[1].similar(m_dof[0]))
        return;

    const float transitionTime = transitionTimeCommand->GetValue();
    if (transitionTime <= EPS)
    {
        m_dof[1] = m_dof[0];
        return;
    }

    float td = Device.fTimeDelta;
    Fvector diff;
    diff.sub(m_dof[0], m_dof[2]);
    diff.mul(td / transitionTime);
    m_dof[1].add(diff);
    (m_dof[0].x < m_dof[2].x) ? clamp(m_dof[1].x, m_dof[0].x, m_dof[2].x) : clamp(m_dof[1].x, m_dof[2].x, m_dof[0].x);
    (m_dof[0].y < m_dof[2].y) ? clamp(m_dof[1].y, m_dof[0].y, m_dof[2].y) : clamp(m_dof[1].y, m_dof[2].y, m_dof[0].y);
    (m_dof[0].z < m_dof[2].z) ? clamp(m_dof[1].z, m_dof[0].z, m_dof[2].z) : clamp(m_dof[1].z, m_dof[2].z, m_dof[0].z);
}

void CGamePersistent::OnSectorChanged(IRender_Sector::sector_id_t sector)
{
    // a level drawn under the main menu has no game and no HUD
    if (g_pGameLevel && CurrentGameUI())
        ui::hud().sector = u32(sector);
}

void CGamePersistent::OnAssetsChanged()
{
    IGame_Persistent::OnAssetsChanged();
    StringTable().rescan();
}
