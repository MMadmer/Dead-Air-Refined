#include "stdafx.h"
#pragma hdrstop

#include "IGame_Persistent.h"
#include "GameFont.h"
#include "ILoadingScreen.h"
#include "Load/LoadingPace.h"
#include "PerformanceAlert.hpp"
#include "xrLocalization/StringTable.h"
#include "xrScriptEngine/script_engine.hpp"

#include "IGame_Level.h"
#include "EffectStage.h"
#include "XR_IOConsole.h"
#include "Render.h"
#include "ObjectRef.h"
#include "PS_instance.h"
#include "CustomHUD.h"
#include "da_loading_presenter.h"
#include "xrAssets/Lane.h"
#include "xrCore/ReadAhead.h"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrPhoto/Look.h"

#include <SDL3/SDL_events.h>

IGame_Persistent* g_pGamePersistent = nullptr;

namespace
{
// When the player asked for a level, and how long the menu took to close: the loading screen's first frame and the
// level's say it.
struct
{
    u32 at, menu;
    bool screen_awaited, level_awaited;
} g_load_asked{};
} // namespace

IGame_Persistent::IGame_Persistent()
{
    eStart = Engine.Event.Handler_Attach("KERNEL:start", this);
    eStartLoad = Engine.Event.Handler_Attach("KERNEL:load", this);
    eDisconnect = Engine.Event.Handler_Attach("KERNEL:disconnect", this);

    Device.seqAppActivate.Add(this);
    Device.seqAppDeactivate.Add(this);

    pEnvironment = xray::weather::CreateEnvironment();

    m_pGShaderConstants = xr_new<ShadersExternalData>(); //--#SM+#--

    GEnv.Sound->set_owners({&handle_of, [](const ObjectHandle object) { return g_objects.holds(object); }});
    m_pSound = GEnv.Sound->create_scene();
    DefaultSoundScene = m_pSound;
}

IGame_Persistent::~IGame_Persistent()
{
    GEnv.Sound->destroy_scene(m_pSound);
    DefaultSoundScene = nullptr;

    Device.seqAppActivate.Remove(this);
    Device.seqAppDeactivate.Remove(this);

    Engine.Event.Handler_Detach(eDisconnect, this);
    Engine.Event.Handler_Detach(eStartLoad, this);
    Engine.Event.Handler_Detach(eStart, this);

    pEnvironment.reset();
    xr_delete(m_pGShaderConstants); //--#SM+#--
}

void IGame_Persistent::OnAppActivate() {}
void IGame_Persistent::OnAppDeactivate() {}

void IGame_Persistent::OnAppStart()
{
    pEnvironment->load();
    // (The weather has named the effects it takes the place of.)
    m_effects = std::make_unique<EffectStage>(*pEnvironment);
    m_effects_time = Device.dwTimeGlobal;
}

void IGame_Persistent::OnAppEnd()
{
    pEnvironment->unload();
    OnGameEnd();
    m_effects.reset();

    for (auto& level : Levels)
    {
        xr_free(level.folder);
        xr_free(level.name);
    }
    Levels.clear();
}

void IGame_Persistent::Level_Append(pcstr folder)
{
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
    if (id >= Levels.size())
        return;
    if (FS_Path* path = FS.get_path("$level$"); !path->m_Add || xr_stricmp(path->m_Add, Levels[id].folder))
    {
        R_ASSERT3(!m_loading.reached(LEVEL_KNOWN), "The level is another one than the one whose files are being loaded", Levels[id].folder);
        // The loaders look for their files in the level's folder too.
        const Assets::Lane::Pause pause(Assets::lane());
        const ReadAhead::Pause no_reads;
        path->_set(Levels[id].folder);
    }
    Level_Current = id;
    // The level's own files, which the steps of its loading take one after another and the game stands until they are there.
    // Its textures are asked for as they are named.
    ReadAhead::add({}, [](ReadAhead::Batch&) {
        FS_FileSet files;
        FS.file_list(files, "$level$", FS_ListFiles | FS_RootOnly | FS_FullName, "level,level.*");
        for (const FS_File& file : files)
            ReadAhead::add({}, [name = file.name](ReadAhead::Batch& batch) { batch.file(name.c_str()); });
    });
    m_loading.reach(LEVEL_KNOWN);
}

shared_str IGame_Persistent::Level_Name() const
{
    pcstr folder = FS.get_path("$level$")->m_Add;
    if (!folder)
        return {};
    string_path name;
    xr_strcpy(name, folder);
    if (const size_t length = xr_strlen(name); length && name[length - 1] == _DELIMITER)
        name[length - 1] = 0;
    return name;
}

int IGame_Persistent::Level_ID(pcstr name, pcstr ver, bool bSet)
{
    if (!levelsScanned)
        Level_Scan();

    int result = -1;
    bool arch_res = false;

    for (CLocatorAPI::archive& A : FS.m_archives)
    {
        if (!A.file)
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

    if (arch_res)
        OnAssetsChanged();

    if (bSet && result != -1)
        Level_Set(result);
    return result;
}

void IGame_Persistent::OnEvent(EVENT E, u64 P1, u64 P2)
{
    if (E == eStart)
    {
        pstr op_server = pstr(P1);
        pstr op_client = pstr(P2);
        Level_Current = u32(-1);
        R_ASSERT(nullptr == g_pGameLevel);
        g_load_asked.at = Device.TimeContinualNow();
        Console->Execute("main_menu off");
        Console->Hide();
        g_load_asked.menu = Device.TimeContinualNow() - g_load_asked.at;
        g_load_asked.screen_awaited = g_load_asked.level_awaited = true;
        // The screen is up before the first step: the level's object alone (the hands, their motions) takes seconds.
        LoadBegin();
        LoadShow();
        const u32 shown = Device.TimeContinualNow();
        //-----------------------------------------------------------
        PreStart(op_server);
        //-----------------------------------------------------------
        g_pGameLevel = CreateLevel();
        R_ASSERT(g_pGameLevel);
        Msg("* [loading] the level's object made in %u ms", Device.TimeContinualNow() - shown);
        Start(op_server);
        g_pGameLevel->net_Start(op_server, op_client);
        LoadEnd();
        xr_free(op_server);
        xr_free(op_client);
    }
    else if (E == eDisconnect)
    {
        if (pInput && Engine.Event.Peek("KERNEL:quit"))
            pInput->GrabInput(false);

        if (LeaveLevel() && !Engine.Event.Peek("KERNEL:quit") && !Engine.Event.Peek("KERNEL:start"))
        {
            Console->Execute("main_menu off");
            Console->Execute("main_menu on");
        }
        Disconnect();
    }
}

void IGame_Persistent::PreStart(pcstr op)
{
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

bool IGame_Persistent::LeaveLevel()
{
    // What still loads beside the main line reads the level and the game.
    m_loading.drop();
    if (!g_pGameLevel)
        return false;

    const bool show = Console->bVisible;
    Console->Hide();
    g_pGameLevel->net_Stop();
    DestroyLevel(g_pGameLevel);
    if (show)
        Console->Show();
    return true;
}

void IGame_Persistent::Disconnect()
{
    // clear "need to play" particles
    destroy_particles(true);
}

void IGame_Persistent::OnGameStart()
{
    LoadTitle("st_prefetching_objects");
    if (strstr(Core.Params, "-prefetch"))
        Prefetch();
}

void IGame_Persistent::Prefetch()
{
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

void IGame_Persistent::OnGameEnd()
{
    ObjectPool.clear();
    GEnv.Render->models_Clear(true);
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

xray::load::Graph& IGame_Persistent::LoadPlan()
{
    m_loading.begin({[this](pcstr title) { LoadTitle(title); },
        [this]
        {
            // A window whose messages nobody takes for seconds is taken for a dead one. They wait in the queue for the
            // program's loop.
            SDL_PumpEvents();
            LoadPump();
        }},
        !!strstr(Core.Params, "-load_serial"));
    m_loading.add({.name = LEVEL_KNOWN, .lane = xray::load::Lane::Mark});
    return m_loading;
}

void IGame_Persistent::LoadStart()
{
    const xr_string refusal = m_loading.start();
    R_ASSERT3(refusal.empty(), "The level cannot be loaded", refusal.c_str());
}

void IGame_Persistent::LoadAdvance()
{
    m_loading.advance();
    if (m_loading.active())
        return;
    for (const xr_string& line : m_loading.report())
        Msg("%s", line.c_str());
}

void IGame_Persistent::LoadRun()
{
    while (m_loading.active())
        LoadAdvance();
}

void IGame_Persistent::LoadBegin()
{
    ll_dwReference++;
    if (1 == ll_dwReference)
    {
        loaded = false;
        phase_timer.Start();
        load_stage = 0;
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
        if (map_name.size())
            m_pLoadingScreen->SetLevelName(map_name.c_str());

        bool noTips = false;
        string512 buff;
        u8 tip_num;
        luabind::functor<u8> m_functor;
        if (GEnv.ScriptEngine->functor("loadscreen.get_tip_number", m_functor))
            tip_num = m_functor(map_name.c_str());
        else
            noTips = true;
        if (noTips)
            return;

        string64 tip_id;
        xr_sprintf(tip_id, "ls_tip_%d", tip_num);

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

    if (GameType() == eGameIDSingle && !xr_strcmp(m_game_params.m_alife, "alife"))
        max_load_stage = 17;
    else
        max_load_stage = 13;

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
    m_load_drawn = Device.TimeContinualNow();

    Device.dwFrame += 1;

    // The loading screen's own presenter shows it: a frame of the game's only to hand it what changed.
    if (da_loading_presenter_shown() && m_pLoadingScreen->IsShown() && !m_pLoadingScreen->NeedsPublish())
        return;

    if (!Device.RenderBegin())
        return;

    load_draw_internal();

    Device.RenderEnd();
    if (std::exchange(g_load_asked.screen_awaited, false))
        Msg("* [loading] the screen's first frame %u ms after the level was asked for (the menu closed in %u ms)",
            Device.TimeContinualNow() - g_load_asked.at, g_load_asked.menu);
}

void IGame_Persistent::LoadShown()
{
    if (std::exchange(g_load_asked.level_awaited, false))
        Msg("* [loading] the level is in the picture %.2f s after it was asked for", (Device.TimeContinualNow() - g_load_asked.at) / 1000.f);
}

// Between the steps of the loading and while its main line waits: what moves on the loading screen (a video, a GIF, a
// shader, the bar) keeps moving where the screen has no presenter of its own.
void IGame_Persistent::LoadPump() const
{
    // A frame of the loading screen takes no more than its share of the loading.
    static u32 cost = 0;
    if (loaded || !ll_dwReference || load_screen_renderer.IsActive() || !m_pLoadingScreen->IsShown() || da_loading_presenter_shown() ||
        Device.TimeContinualNow() - m_load_drawn < std::max(g_loading_pace->draw_every, g_loading_pace->rest * cost))
        return;
    const u32 began = Device.TimeContinualNow();
    LoadDraw();
    cost = Device.TimeContinualNow() - began;
    ++m_load_pumps;
    m_load_pump_ms += cost;
}

void IGame_Persistent::load_draw_internal() const
{
    const u32 now = Device.TimeContinualNow();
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
    SpatialSpace.update();

    if (!Device.Paused() || Device.dwPrecacheFrame || photo::g_look.on)
        pEnvironment->OnFrame();

    // Recursive lock: the delete below re-enters it from ~CPS_Instance.
    ScopeLock scope{ &ps_lock };
    stats.Starting = u32(ps_needtoplay.size());
    stats.Active = u32(ps_active.size());
    stats.Destroying = u32(ps_destroy.size());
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
        CPS_Instance* psi = ps_destroy.back();
        VERIFY(psi);
        ps_destroy.pop_back();
        psi->PSI_internal_delete();
    }
}

void IGame_Persistent::destroy_particles(const bool& all_particles)
{
    ScopeLock scope{ &ps_lock };
    ps_needtoplay.clear();

    while (ps_destroy.size())
    {
        CPS_Instance* psi = ps_destroy.back();
        VERIFY(psi);
        ps_destroy.pop_back();
        psi->PSI_internal_delete();
    }

    // delete active particles
    if (all_particles)
    {
        for (; !ps_active.empty();)
            ps_active.back()->PSI_internal_delete();
    }
    else
    {
        // An instance that is deleted leaves the list of the active ones.
        const ScratchScope scratch;
        ScratchVector<CPS_Instance*> deleted(scratch);
        for (CPS_Instance* psi : ps_active)
        {
            if (psi->destroy_on_game_load())
                deleted.push_back(psi);
        }
        for (CPS_Instance* psi : deleted)
            psi->PSI_internal_delete();
    }

    VERIFY(ps_needtoplay.empty() && ps_destroy.empty() && (!all_particles || ps_active.empty()));
}

void IGame_Persistent::UpdateParticles()
{
    if (!m_effects)
        return;
    {
        ScopeLock scope{ &ps_lock };
        ps_frame.assign(ps_active.begin(), ps_active.end());
    }
    const u32 now = Device.dwTimeGlobal;
    float dt = float(now - std::exchange(m_effects_time, now)) * 0.001f;
    for (CPS_Instance* psi : ps_frame)
        psi->Obey(now - psi->m_lived);
    dt = m_effects->Tick(dt);
    for (CPS_Instance* psi : ps_frame)
        psi->Settle(now - std::exchange(psi->m_lived, now));
    GEnv.Render->OnEffectsShown(m_effects->show(), dt);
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
    GEnv.Render->OnAssetsChanged();
}

void IGame_Persistent::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    // XXX: move to particle engine
    stats.FrameEnd();
    font.OutNext("Particles:");
    font.OutNext("- starting:   %u", stats.Starting);
    font.OutNext("- active:     %u", stats.Active);
    font.OutNext("- destroying: %u", stats.Destroying);
    if (m_effects)
    {
        const effects::PlayerCount& count = m_effects->player().count();
        font.OutNext("- playing:    %u, %u of them unseen, %u particles", count.instances, count.asleep, count.particles);
        font.OutNext("- time:       %.2f ms", count.milliseconds + m_effects->show().milliseconds());
    }
    stats.FrameStart();
}
