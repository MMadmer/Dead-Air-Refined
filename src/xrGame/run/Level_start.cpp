#include "StdAfx.h"
#include "object/Level.h"
#include "level/Level_Bullet_Manager.h"
#include "base/ai_space.h"
#include "alife/alife_graph_registry.h"
#include "alife/alife_level_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "interface/GameUI.h"
#include "level/physics_game.h"
#include "level/da_snow_bake.h"
#include "alife/saved_game_wrapper.h"
#include "alife/saved_group.h"
#include "level/ground_water_game.h"
#include "level/loading_screen.h"
#include "level/voxel_terrain_game.h"
#include "xrAssets/Lane.h"
#include "xrServices/ContentService.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/device.h"
#include "xrPhysics/IPHWorld.h"
#include "alife/alife_simulator_base.h"
#include "alife/alife_switch_manager.h"
#include "base/safe_map_iterator.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/Load/LoadGraph.h"
#include "xrScriptEngine/script_engine.hpp"
#include "alife/xrServer.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_Abstract.h"

namespace
{
// The scripts begin every game by this function: without it a world would come up that nothing runs.
bool CanBeginGame()
{
    const pcstr begins = pSettings->read_if_exists<pcstr>("alife", "start_game_callback", "");
    luabind::functor<void> functor;
    ai(); // the first one who asks for it starts the scripts
    if (GEnv.ScriptEngine->functor(begins, functor))
        return true;
    Msg("! Cannot start a game: the scripts have no function [%s], [alife] start_game_callback names it.", begins);
    return false;
}
} // namespace

bool CLevel::net_Start(const char* op_server, const char* op_client)
{
    CrashReporter::BeginOperation("level_start");
    g_pGamePersistent->LoadBegin();

    m_caServerOptions = op_server;
    m_caClientOptions = op_client;
    m_start_failed = false;

    using xray::load::Lane;
    xray::load::Graph& load = g_pGamePersistent->LoadPlan();
    load.add({.name = "the server", .work = [this] { StartServer(); }, .rest = true});
    // The level is known as soon as the player's server object is registered, somewhere in the middle of it.
    load.add({.name = "the world of the save", .work = [this] { StartWorld(); }, .rest = true});
    load.add({.name = "the level is found", .work = [this] { FindLevel(); }});
    PlanWorld(load);
    load.add_after(IRender::LEVEL_SHADERS, {.name = "the models around the player", .work = [this] { AnnounceModels(); }});
    // The level's collision is whole then; the renderer's ground and the fields below read what was dug.
    load.add_after(IRender::LEVEL_STANDS, {.name = "the terrain's edits", .needs = {IRender::LEVEL_STANDS}, .work = &VoxelGame::OnLevelLoaded});
    load.add_after(IRender::LEVEL_STANDS, {.name = "the wetness of the ground", .needs = {IRender::LEVEL_STANDS}, .work = &GroundGame::OnLevelLoaded});
    load.add({.name = "the world's fields", .needs = {IRender::LEVEL_STANDS, "the terrain's edits"}, .lane = Lane::Beside,
        .work = [this] { da_bake_world_fields(ObjectSpace); }});
    load.add({.name = "the paths", .work = [this] { LoadObjects(); }, .title = "st_loading_ai_objects", .rest = true});
    load.add({.name = "the physics", .work = [this] { LoadPhysics(); }, .title = "st_client_spawning", .rest = true});
    load.add({.name = "the textures", .work = [this] { LoadTextures(); }, .title = "st_loading_textures", .rest = true});
    load.add({.name = "the level's things", .work = [this] { LoadThings(); }});
    load.add({.name = "the player", .needs = {"the world's fields"}, .work = [this] { JoinWorld(); }, .rest = true});
    load.add({.name = "the end", .work = [this] { FinishStart(); }});
    g_pGamePersistent->LoadStart();
    return true;
}

void CLevel::FailStart()
{
    m_start_failed = true;
    g_pGamePersistent->Loading().give_up();
}

void CLevel::StartServer()
{
    // The content gate stands here and not on the menu's buttons: every way into a level leads through this step -
    // `start`, `-start`, a new game, a load, a change of level, the commands user.ltx runs - and a level without its
    // content is a crash. It refuses as any other failed start does: FinishStart takes the level down.
    if (ContentService::PlayBlocked())
    {
        Msg("! Cannot start a level: %s", ContentService::BlockReason().c_str());
        Msg("! Run `dar_content_verify` after repairing the installation.");
        FailStart();
        return;
    }
    if (!m_caServerOptions.size())
    {
        Msg("! Cannot start a level: no level is named.");
        FailStart();
        return;
    }

    const IGame_Persistent::params& params = g_pGamePersistent->m_game_params;
    if (!xr_strcmp(params.m_alife, "alife") && !CanBeginGame())
    {
        FailStart();
        return;
    }

    g_pGamePersistent->LoadTitle("st_server_starting");

    Server = xr_new<xrServer>();
    if (!xr_strcmp(params.m_new_or_load, "load") && CSavedGameWrapper::settle(params.m_game_or_spawn))
        SavedGroups::prepare(params.m_game_or_spawn);

    if (xr_strcmp(params.m_alife, "alife"))
    {
        string64 level;
        m_name = _GetItem(m_caServerOptions.c_str(), 0, level, '/');
        g_pGamePersistent->LoadTitle(nullptr, true, m_name);

        if (g_pGamePersistent->Level_ID(m_name.c_str(), "1.0", true) < 0)
        {
            Log("Can't find level: ", m_name.c_str());
            FailStart();
        }
    }
}

void CLevel::StartWorld()
{
    Server->Connect(m_caServerOptions);
    Server->SLS_Default();
    m_name = Server->level_name(m_caServerOptions);
    g_pGamePersistent->LoadTitle(nullptr, true, m_name);
}

void CLevel::FindLevel()
{
    if (g_pGamePersistent->Level_ID(m_name.c_str(), "1.0", true) == -1)
    {
        Msg("! Level (name:%s) not found", m_name.c_str());
        FailStart();
    }
}

// Whatever stands within the distance the simulation brings objects to life at will be made in the first updates of the
// level: the loaders read its models meanwhile.
void CLevel::AnnounceModels()
{
    const CALifeSimulator* alife = ai().get_alife();
    if (!alife || !alife->graph().actor())
        return;
    const auto announce = [&](const auto& self, CSE_Abstract& object) -> void
    {
        if (const CSE_Visual* visual = object.visual(); visual && visual->get_visual() && *visual->get_visual())
            GEnv.Render->model_Announce(visual->get_visual(), {.of_level = true});
        for (const u16 id : object.children)
            if (CSE_Abstract* child = alife->objects().object(id, true))
                self(self, *child);
    };
    const Fvector& player = alife->graph().actor()->o_Position;
    for (const auto& [id, object] : alife->graph().level().objects())
        if (player.distance_to(object->o_Position) <= alife->online_distance())
            announce(announce, *object);
}

void CLevel::LoadPhysics()
{
    create_physics_world(&ObjectSpace, &physics_objects(), Device);
    R_ASSERT(physics_world());
    physics_world()->set_default_contact_shotmark(ContactShotMark);
    physics_world()->set_default_character_contact_shotmark(CharacterContactShotMark);
}

void CLevel::LoadTextures()
{
    GEnv.Render->DeferredLoad(FALSE);
    GEnv.Render->ResourcesDeferredUpload();
    LL_CheckTextures();
}

void CLevel::JoinWorld()
{
    Server->ConnectPlayer();
    m_configured = true;

    pHUD->Load();
    pHUD->OnConnected();

    g_pGamePersistent->LoadTitle("st_client_synchronising");
    Device.PreCache(g_loading_screen->frames, true);
}

void CLevel::FinishStart()
{
    BulletManager().Clear();
    BulletManager().Load();

    g_pGamePersistent->LoadEnd();
    CrashReporter::SetLocation(m_name.c_str());
    CrashReporter::EndOperation();

    if (m_start_failed)
    {
        Msg("! Failed to start the level.");
        if (Server)
        {
            Server->Disconnect();
            xr_delete(Server);
        }
        g_pGamePersistent->DestroyLevel(g_pGameLevel); // XXX: level destroying itself!!!
        Console->Execute("main_menu on");
        return;
    }

    if (strstr(Core.Params, "-$"))
    {
        string4096 buf{};
        string256 cmd{}, param{};
        const int result = scan(strstr(Core.Params, "-$") + 2, cmd, param);
        if (result == 2)
        {
            strconcat(buf, cmd, " ", param);
            Console->Execute(buf);
        }
        else
            Log("! The key '-$' is not being used correctly. Correct format: -$ <command> <param>");
    }

    if (CurrentGameUI())
        CurrentGameUI()->OnConnected();
}
