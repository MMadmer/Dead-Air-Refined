#include "stdafx.h"
#pragma hdrstop

#include "IGame_Persistent.h"
#include "GameFont.h"
#include "ILoadingScreen.h"
#include "PerformanceAlert.hpp"
#include "StringTable/StringTable.h"
#include "xrScriptEngine/script_engine.hpp"

#ifndef _EDITOR
#include "Environment.h"
#include "IGame_Level.h"
#include "XR_IOConsole.h"
#include "Render.h"
#include "PS_instance.h"
#include "CustomHUD.h"
#include "da_media.h"
#include "da_loading_presenter.h"
#include "xrCore/Threading/TaskManager.hpp"
#endif

ENGINE_API IGame_Persistent* g_pGamePersistent = nullptr;

namespace
{
// When the player asked for a level, and how long the menu took to close: the loading screen's first frame says it.
struct
{
    u32 at, menu;
    bool armed;
} g_load_asked{};
} // namespace

IGame_Persistent::IGame_Persistent()
{
    ZoneScoped;

    eStart = Engine.Event.Handler_Attach("KERNEL:start", this);
    eStartLoad = Engine.Event.Handler_Attach("KERNEL:load", this);
    eDisconnect = Engine.Event.Handler_Attach("KERNEL:disconnect", this);
    eStartMPDemo = Engine.Event.Handler_Attach("KERNEL:start_mp_demo", this);

    Device.seqFrame.Add(this, REG_PRIORITY_HIGH + 1);
    Device.seqAppActivate.Add(this);
    Device.seqAppDeactivate.Add(this);

    pEnvironment = xr_new<CEnvironment>();

    m_pGShaderConstants = xr_new<ShadersExternalData>(); //--#SM+#--

    m_pSound = GEnv.Sound->create_scene();
    DefaultSoundScene = m_pSound;
}

IGame_Persistent::~IGame_Persistent()
{
    ZoneScoped;

    GEnv.Sound->destroy_scene(m_pSound);
    DefaultSoundScene = nullptr;

    Device.seqFrame.Remove(this);
    Device.seqAppActivate.Remove(this);
    Device.seqAppDeactivate.Remove(this);

    Engine.Event.Handler_Detach(eDisconnect, this);
    Engine.Event.Handler_Detach(eStartLoad, this);
    Engine.Event.Handler_Detach(eStart, this);
    Engine.Event.Handler_Detach(eStartMPDemo, this);

#ifndef _EDITOR
    xr_delete(pEnvironment);
#endif
    xr_delete(m_pGShaderConstants); //--#SM+#--
}

void IGame_Persistent::OnAppActivate() {}
void IGame_Persistent::OnAppDeactivate() {}

void IGame_Persistent::OnAppStart()
{
    ZoneScoped;

#ifndef _EDITOR
    Environment().load();
#endif
}

void IGame_Persistent::OnAppEnd()
{
    ZoneScoped;

#ifndef _EDITOR
    Environment().unload();
#endif
    OnGameEnd();

    for (auto& level : Levels)
    {
        xr_free(level.folder);
        xr_free(level.name);
    }
    Levels.clear();
}

void IGame_Persistent::Level_Append(pcstr folder)
{
    ZoneScoped;
    string_path N1, N2, N3, N4;

    strconcat(N1, folder, "level");
    strconcat(N2, folder, "level.ltx");
    strconcat(N3, folder, "level.geom");
    strconcat(N4, folder, "level.cform");

    if (FS.exist("$game_levels$", N1) &&
        FS.exist("$game_levels$", N2) &&
        FS.exist("$game_levels$", N3) &&
        FS.exist("$game_levels$", N4))
    {
        Levels.emplace_back(sLevelInfo{ xr_strdup(folder), nullptr });
    }
}

void IGame_Persistent::Level_Scan()
{
    ZoneScoped;
    levelsScanned = true;

    for (auto& level : Levels)
    {
        xr_free(level.folder);
        xr_free(level.name);
    }
    Levels.clear();

    xr_vector<char*>* folder = FS.file_list_open("$game_levels$", FS_ListFolders | FS_RootOnly);
    if (!folder)
    {
        Log("! No levels found in game data");
        return;
    }

    for (cpcstr i : *folder)
        Level_Append(i);

    FS.file_list_close(folder);
}

void IGame_Persistent::Level_Set(u32 id)
{
    ZoneScoped;

    if (id >= Levels.size())
        return;
    FS.get_path("$level$")->_set(Levels[id].folder);
    Level_Current = id;
}

int IGame_Persistent::Level_ID(pcstr name, pcstr ver, bool bSet)
{
    ZoneScoped;

    if (!levelsScanned)
        Level_Scan();

    int result = -1;
    bool arch_res = false;

    for (CLocatorAPI::archive& A : FS.m_archives)
    {
        if (!A.hSrcFile)
        {
            cpcstr ln = A.header->r_string("header", "level_name");
            cpcstr lv = A.header->r_string("header", "level_ver");
            if (0 == xr_stricmp(ln, name) && 0 == xr_stricmp(lv, ver))
            {
                FS.LoadArchive(A);
                arch_res = true;
            }
        }
    }

    if (arch_res)
        Level_Scan();

    string256 buffer;
    strconcat(sizeof(buffer), buffer, name, DELIMITER);
    for (u32 I = 0; I < Levels.size(); ++I)
    {
        if (0 == xr_stricmp(buffer, Levels[I].folder))
        {
            result = int(I);
            break;
        }
    }

    if (bSet && result != -1)
        Level_Set(result);

    if (arch_res)
        g_pGamePersistent->OnAssetsChanged();
    return result;
}

CInifile* IGame_Persistent::GetArchiveHeader(pcstr name, pcstr ver)
{
    for (const CLocatorAPI::archive& A : FS.m_archives)
    {
        if (!A.header)
            continue;

        cpcstr ln = A.header->r_string("header", "level_name");
        cpcstr lv = A.header->r_string("header", "level_ver");
        if (0 == xr_stricmp(ln, name) && 0 == xr_stricmp(lv, ver))
        {
            return A.header;
        }
    }
    return nullptr;
}

void IGame_Persistent::OnEvent(EVENT E, u64 P1, u64 P2)
{
    ZoneScoped;

    if (E == eStart)
    {
        pstr op_server = pstr(P1);
        pstr op_client = pstr(P2);
        Level_Current = u32(-1);
        R_ASSERT(nullptr == g_pGameLevel);
        g_load_asked.at = da_media_time();
        Console->Execute("main_menu off");
        Console->Hide();
        g_load_asked.menu = da_media_time() - g_load_asked.at;
        g_load_asked.armed = true;
        // The screen is up before the first step: the level's object alone (the hands, their motions) takes seconds.
        LoadBegin();
        LoadShow();
        const u32 shown = da_media_time();
        //-----------------------------------------------------------
        PreStart(op_server);
        //-----------------------------------------------------------
        g_pGameLevel = CreateLevel();
        R_ASSERT(g_pGameLevel);
        Msg("* [loading] the level's object made in %u ms", da_media_time() - shown);
        Start(op_server);
        g_pGameLevel->net_Start(op_server, op_client);
        LoadEnd();
        xr_free(op_server);
        xr_free(op_client);
    }
    else if (E == eDisconnect)
    {
        if (pInput != nullptr && true == Engine.Event.Peek("KERNEL:quit"))
            pInput->GrabInput(false);

        if (g_pGameLevel)
        {
            const bool show = Console->bVisible;
            Console->Hide();
            g_pGameLevel->net_Stop();
            DestroyLevel(g_pGameLevel);
            if (show)
                Console->Show();

            if ((false == Engine.Event.Peek("KERNEL:quit")) && (false == Engine.Event.Peek("KERNEL:start")))
            {
                Console->Execute("main_menu off");
                Console->Execute("main_menu on");
            }
        }
        Disconnect();
    }
    else if (E == eStartMPDemo)
    {
        pstr demo_file = pstr(P1);

        R_ASSERT(nullptr == g_pGameLevel);

        Console->Execute("main_menu off");
        Console->Hide();
        Device.Reset(false);

        g_pGameLevel = CreateLevel();
        VERIFY(g_pGameLevel);
        const shared_str server_options = g_pGameLevel->OpenDemoFile(demo_file);

        //-----------------------------------------------------------
        PreStart(server_options.c_str());
        //-----------------------------------------------------------

        LoadBegin();
        Start(""); // server_options.c_str()); - no prefetch !
        g_pGameLevel->net_StartPlayDemo();
        LoadEnd();

        xr_free(demo_file);
    }
}

void IGame_Persistent::PreStart(pcstr op)
{
    ZoneScoped;

    string256 prev_type;
    params new_game_params;
    xr_strcpy(prev_type, m_game_params.m_game_type);
    new_game_params.parse_cmd_line(op);

    // change game type
    if (0 != xr_strcmp(prev_type, new_game_params.m_game_type))
    {
        OnGameEnd();
    }
}
void IGame_Persistent::Start(pcstr op)
{
    ZoneScoped;

    string256 prev_type;
    xr_strcpy(prev_type, m_game_params.m_game_type);
    m_game_params.parse_cmd_line(op);
    // change game type
    if ((0 != xr_strcmp(prev_type, m_game_params.m_game_type)))
    {
        if (*m_game_params.m_game_type)
            OnGameStart();
    }
    else
        UpdateGameType();

    VERIFY(ps_destroy.empty());
}

void IGame_Persistent::Disconnect()
{
    ZoneScoped;
#ifndef _EDITOR
    // clear "need to play" particles
    destroy_particles(true);
#endif
}

void IGame_Persistent::OnGameStart()
{
    ZoneScoped;
#ifndef _EDITOR
    LoadTitle("st_prefetching_objects");
    if (strstr(Core.Params, "-prefetch"))
        Prefetch();
#endif
}

#ifndef _EDITOR
void IGame_Persistent::Prefetch()
{
    ZoneScoped;

    // prefetch game objects & models
    CTimer timer;
    timer.Start();
    const auto memoryBefore = Memory.mem_usage();

    Log("Loading objects...");
    ObjectPool.prefetch();

    Log("Loading models...");
    GEnv.Render->models_Prefetch();

    Log("Loading textures...");
    GEnv.Render->ResourcesDeferredUpload();

    const auto memoryAfter = Memory.mem_usage() - memoryBefore;

    Msg("* [prefetch] time:   %d ms", timer.GetElapsed_ms());
    Msg("* [prefetch] memory: %d Kb", memoryAfter / 1024);
}
#endif

void IGame_Persistent::OnGameEnd()
{
    ZoneScoped;

#ifndef _EDITOR
    ObjectPool.clear();
    GEnv.Render->models_Clear(true);
#endif
}

namespace
{
// how the loading screen kept up, for the log at the loading's end: frames drawn, the longest wait between two
struct LoadFrames
{
    u32 count{};
    u32 last{};
    u32 longest{};
    int longest_at{}; // the step it came after
} load_frames;
} // namespace

void IGame_Persistent::LoadBegin()
{
    ll_dwReference++;
    if (1 == ll_dwReference)
    {
        loaded = false;
        phase_timer.Start();
        load_stage = 0;
        m_load_thread = std::this_thread::get_id();
    }
}

void IGame_Persistent::LoadEnd()
{
    ll_dwReference--;
    if (0 == ll_dwReference)
    {
        Msg("* phase time: %d ms", phase_timer.GetElapsed_ms());
        Msg("* phase cmem: %d K", Memory.mem_usage() / 1024);
        if (load_frames.count)
            Msg("* [loading] the game drew %u frame(s) of the loading screen, %u between the steps (%u ms); the longest wait %u ms, at step %d",
                load_frames.count, m_load_pumps, m_load_pump_ms, load_frames.longest, load_frames.longest_at);
        m_load_pumps = m_load_pump_ms = 0;
        load_frames = {};
        Console->Execute("stat_memory");
        loaded = true;
    }
}

void IGame_Persistent::LoadTitle(pcstr ls_title, bool change_tip, shared_str map_name)
{
    ZoneScoped;

    if (ls_title)
    {
        string256 buff;
        xr_sprintf(buff, "%s%s", StringTable().translate(ls_title).c_str(), "...");
        m_pLoadingScreen->SetStageTitle(buff);
    }
    else if (!change_tip)
        m_pLoadingScreen->SetStageTitle("");

    if (change_tip)
    {
        ZoneScopedN("Change tip");

        if (map_name.size())
            m_pLoadingScreen->SetLevelName(map_name.c_str());

        bool noTips = false;
        string512 buff;
        u8 tip_num;
        luabind::functor<u8> m_functor;
        const bool is_single = !xr_strcmp(m_game_params.m_game_type, "single");
        if (is_single)
        {
            if (GEnv.ScriptEngine->functor("loadscreen.get_tip_number", m_functor))
                tip_num = m_functor(map_name.c_str());
            else
                noTips = true;
        }
        else
        {
            if (GEnv.ScriptEngine->functor("loadscreen.get_mp_tip_number", m_functor))
                tip_num = m_functor(map_name.c_str());
            else
                noTips = true;
        }
        if (noTips)
            return;

        string64 tip_id;
        xr_sprintf(tip_id, is_single ? "ls_tip_%d" : "ls_mp_tip_%d", tip_num);

        // The tip is shown whole or not at all. A string the game does not define comes back as its
        // raw id, and a game can replace the tips while leaving the number caption out.
        shared_str header, number, tip;
        if (StringTable().translate("ls_header", header) && StringTable().translate("ls_tip_number", number) &&
            StringTable().translate(tip_id, tip))
        {
            xr_sprintf(buff, "%s%d:", number.c_str(), tip_num);
            m_pLoadingScreen->SetStageTip(header.c_str(), buff, tip.c_str());
        }
        else
            m_pLoadingScreen->SetStageTip(nullptr, nullptr, nullptr);
    }

    LoadStage();
}

void IGame_Persistent::LoadShow()
{
    ZoneScoped;

    VERIFY(ll_dwReference);
    m_pLoadingScreen->Show(true);
    m_pLoadingScreen->Update(0, 1);
    LoadDraw();
}

void IGame_Persistent::LoadStage(bool draw /*= true*/)
{
    VERIFY(ll_dwReference);
    if (!load_screen_renderer.IsActive())
    {
        Msg("* phase time: %d ms", phase_timer.GetElapsed_ms());
        Msg("* phase cmem: %d K", Memory.mem_usage() / 1024);
        phase_timer.Start();
    }

    if (GameType() == 1 && !xr_strcmp(m_game_params.m_alife, "alife"))
        max_load_stage = 18;
    else
        max_load_stage = 14;

    m_pLoadingScreen->Show(true);
    m_pLoadingScreen->Update(load_stage, max_load_stage);

    if (draw)
        LoadDraw();
    ++load_stage;
}

void IGame_Persistent::LoadDraw() const
{
    if (loaded)
        return;
    m_load_drawn = da_media_time();

    Device.dwFrame += 1;

    // The loading screen's own presenter shows it: a frame of the game's only to hand it what changed.
    if (da_loading_presenter_shown() && m_pLoadingScreen->IsShown() && !m_pLoadingScreen->NeedsPublish())
        return;

    if (!Device.RenderBegin())
        return;

    // XXX: fix dedicated server
    //if (GEnv.isDedicatedServer)
    //    Console->OnRender();
    //else
        load_draw_internal();

    Device.RenderEnd();
    if (g_load_asked.armed)
    {
        Msg("* [loading] the screen's first frame %u ms after the level was asked for (the menu closed in %u ms)",
            da_media_time() - g_load_asked.at, g_load_asked.menu);
        g_load_asked = {};
    }
}

void IGame_Persistent::LoadPump() const
{
    // A frame of the loading screen takes its share of the loading: at most a tenth, at most 30 a second.
    static bool inside = false;
    static u32 cost = 0;
    if (inside || loaded || !ll_dwReference || load_screen_renderer.IsActive() || !m_pLoadingScreen->IsShown() || da_loading_presenter_shown() ||
        std::this_thread::get_id() != m_load_thread || da_media_time() - m_load_drawn < std::max(33u, 9 * cost))
        return;
    inside = true;
    const u32 began = da_media_time();
    LoadDraw();
    cost = da_media_time() - began;
    ++m_load_pumps;
    m_load_pump_ms += cost;
    inside = false;
}

void IGame_Persistent::LoadInBackground(const std::function<void()>& work) const
{
    if (loaded || !ll_dwReference || load_screen_renderer.IsActive() || std::this_thread::get_id() != m_load_thread)
    {
        work();
        return;
    }
    // The loading screen's own presenter draws it meanwhile; without it, a worker does the step and this
    // thread draws the screen.
    if (da_loading_presenter_shown())
    {
        work();
        return;
    }
    // (A task of the scheduler's: a parallel_for inside it spreads over the workers.)
    Task& task = TaskScheduler->AddTask([&work] { work(); });
    while (!task.IsFinished())
    {
        LoadPump();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    TaskScheduler->Wait(task);
}

void IGame_Persistent::load_draw_internal() const
{
    const u32 now = da_media_time();
    if (load_frames.count++ && now - load_frames.last > load_frames.longest)
    {
        load_frames.longest = now - load_frames.last;
        load_frames.longest_at = load_stage;
    }
    load_frames.last = now;

    if (m_pLoadingScreen->IsShown() && m_pLoadingScreen->NeedsPublish() && da_loading_presenter_usable())
        m_pLoadingScreen->Publish();
    m_pLoadingScreen->Draw();
}

void IGame_Persistent::ShowLoadingScreen(bool show) const
{
    m_pLoadingScreen->Show(show);
}

void IGame_Persistent::OnFrame()
{
    ZoneScoped;

    SpatialSpace.update();
    SpatialSpacePhysic.update();

#ifndef _EDITOR
    if (!Device.Paused() || Device.dwPrecacheFrame)
        Environment().OnFrame();

    // Recursive lock: the delete below re-enters it from ~CPS_Instance.
    ScopeLock scope{ &ps_lock };
    stats.Starting = ps_needtoplay.size();
    stats.Active = ps_active.size();
    stats.Destroying = ps_destroy.size();
    // Play req particle systems
    while (ps_needtoplay.size())
    {
        CPS_Instance* psi = ps_needtoplay.back();
        ps_needtoplay.pop_back();
        psi->Play(false);
    }
    // Destroy inactive particle systems
    while (ps_destroy.size())
    {
        // u32 cnt = ps_destroy.size();
        CPS_Instance* psi = ps_destroy.back();
        VERIFY(psi);
        if (psi->Locked())
        {
            Log("--locked");
            break;
        }
        ps_destroy.pop_back();
        psi->PSI_internal_delete();
    }
#endif
}

void IGame_Persistent::destroy_particles(const bool& all_particles)
{
    ZoneScoped;

#ifndef _EDITOR
    ScopeLock scope{ &ps_lock };
    ps_needtoplay.clear();

    while (ps_destroy.size())
    {
        CPS_Instance* psi = ps_destroy.back();
        VERIFY(psi);
        VERIFY(!psi->Locked());
        ps_destroy.pop_back();
        psi->PSI_internal_delete();
    }

    // delete active particles
    if (all_particles)
    {
        for (; !ps_active.empty();)
            (*ps_active.begin())->PSI_internal_delete();
    }
    else
    {
        u32 active_size = ps_active.size();
        CPS_Instance** I = (CPS_Instance**)xr_alloca(active_size * sizeof(CPS_Instance*));
        std::copy(ps_active.begin(), ps_active.end(), I);

        CPS_Instance** E = std::remove_if(I, I + active_size, [](CPS_Instance* const& object)
        {
            return (!object->destroy_on_game_load());
        });
        for (; I != E; ++I)
            (*I)->PSI_internal_delete();
    }

    VERIFY(ps_needtoplay.empty() && ps_destroy.empty() && (!all_particles || ps_active.empty()));
#endif
}

//ECO_RENDER add
bool IGame_Persistent::IsMainMenuActive() const
{
    return m_pMainMenu && m_pMainMenu->IsActive();
}

// True when no world is drawn: no level, or a menu over a level that hides it. A main menu that stands on a world
// draws it like a level; with the menu away and no game its world is kept, not drawn.
bool IGame_Persistent::MainMenuActiveOrLevelNotExist() const
{
    if (!g_pWorld)
        return true;
    return IsMainMenuActive() ? !m_pMainMenu->ShowsWorld() : !g_pGameLevel;
}

void IGame_Persistent::OnAssetsChanged()
{
#ifndef _EDITOR
    GEnv.Render->OnAssetsChanged();
#endif
}

void IGame_Persistent::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    // XXX: move to particle engine
    stats.FrameEnd();
    font.OutNext("Particles:");
    font.OutNext("- starting:   %u", stats.Starting);
    font.OutNext("- active:     %u", stats.Active);
    font.OutNext("- destroying: %u", stats.Destroying);
    stats.FrameStart();
}
