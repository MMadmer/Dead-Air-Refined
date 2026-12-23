#include "StdAfx.h"
#include "Level.h"
#include "HUDManager.h"
#include "Level_Bullet_Manager.h"
#include "GameUI.h"
#include "physics_game.h"
#include "saved_game_wrapper.h"
#include "ui/ContentService.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/device.h"
#include "xrPhysics/IPHWorld.h"

extern pureFrame* g_pNetProcessor;

bool CLevel::net_Start(const char* op_server, const char* op_client)
{
    CrashReporter::BeginOperation("level_start");
    g_pGamePersistent->LoadBegin();

    m_caServerOptions = op_server;
    m_caClientOptions = op_client;
    m_start_failed = false;

    for (const LOADING_EVENT& step : { MakeDelegate<&CLevel::StartServer>(this), MakeDelegate<&CLevel::StartWorld>(this),
             MakeDelegate<&CLevel::LoadLevel>(this), MakeDelegate<&CLevel::LoadPhysics>(this),
             MakeDelegate<&CLevel::LoadTextures>(this), MakeDelegate<&CLevel::JoinWorld>(this),
             MakeDelegate<&CLevel::FinishStart>(this) })
        g_loading_events.push_back(step);
    return true;
}

bool CLevel::StartServer()
{
    // The content gate stands here and not on the menu's buttons: every way into a level leads through this step -
    // `start`, `-start`, a new game, a load, a change of level, the commands user.ltx runs - and a level without its
    // content is a crash. It refuses as any other failed start does: FinishStart takes the level down.
    if (ContentService::PlayBlocked())
    {
        Msg("! Cannot start a level: %s", ContentService::BlockReason().c_str());
        Msg("! Run `dar_content_verify` after repairing the installation.");
        m_start_failed = true;
        return true;
    }
    if (!m_caServerOptions.size())
    {
        Msg("! Cannot start a level: no level is named.");
        m_start_failed = true;
        return true;
    }

    g_pGamePersistent->LoadTitle("st_server_starting");

    const IGame_Persistent::params& params = g_pGamePersistent->m_game_params;
    Server = xr_new<xrServer>();
    if (!xr_strcmp(params.m_new_or_load, "load"))
        CSavedGameWrapper::begin_async_load(params.m_game_or_spawn);

    if (xr_strcmp(params.m_alife, "alife"))
    {
        string64 level;
        m_name = _GetItem(m_caServerOptions.c_str(), 0, level, '/');
        g_pGamePersistent->LoadTitle(nullptr, true, m_name);

        if (g_pGamePersistent->Level_ID(m_name.c_str(), "1.0", true) < 0)
        {
            Log("Can't find level: ", m_name.c_str());
            m_start_failed = true;
        }
    }
    return true;
}

bool CLevel::StartWorld()
{
    if (m_start_failed)
        return true;

    Server->Connect(m_caServerOptions);
    Server->SLS_Default();
    m_name = Server->level_name(m_caServerOptions);
    g_pGamePersistent->LoadTitle(nullptr, true, m_name);
    return true;
}

bool CLevel::LoadLevel()
{
    if (m_start_failed)
        return true;

    const int level_id = g_pGamePersistent->Level_ID(m_name.c_str(), "1.0", true);
    if (level_id == -1)
    {
        Msg("! Level (name:%s) not found", m_name.c_str());
        m_start_failed = true;
        return true;
    }
    R_ASSERT2(Load(level_id), "Loading failed.");
    return true;
}

bool CLevel::LoadPhysics()
{
    if (m_start_failed)
        return true;

    g_pGamePersistent->LoadTitle("st_client_spawning");

    create_physics_world(psDeviceFlags.test(mtPhysics), &ObjectSpace, &Objects);
    R_ASSERT(physics_world());
    physics_world()->set_default_contact_shotmark(ContactShotMark);
    physics_world()->set_default_character_contact_shotmark(CharacterContactShotMark);

    Device.seqFrameMT.Remove(g_pNetProcessor);
    Device.seqFrame.Remove(g_pNetProcessor);
    if (psDeviceFlags.test(mtNetwork))
        Device.seqFrameMT.Add(g_pNetProcessor, REG_PRIORITY_HIGH + 2);
    else
        Device.seqFrame.Add(g_pNetProcessor, REG_PRIORITY_LOW - 2);
    return true;
}

bool CLevel::LoadTextures()
{
    if (m_start_failed)
        return true;

    g_pGamePersistent->LoadTitle("st_loading_textures");
    GEnv.Render->DeferredLoad(FALSE);
    GEnv.Render->ResourcesDeferredUpload();
    LL_CheckTextures();
    return true;
}

bool CLevel::JoinWorld()
{
    if (m_start_failed)
        return true;

    game = xr_new<game_cl_GameState>();
    R_ASSERT(Load_GameSpecific_After());

    Server->ConnectPlayer();
    m_configured = true;

    pHUD->Load();
    pHUD->OnConnected();

    g_pGamePersistent->LoadTitle("st_client_synchronising");
    Device.PreCache(60, true);
    return true;
}

bool CLevel::FinishStart()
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
        return true;
    }

    if (strstr(Core.Params, "-$"))
    {
        string4096 buf{};
        string256 cmd{}, param{};
        const int result = sscanf(strstr(Core.Params, "-$") + 2, "%255s %255s", cmd, param);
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
    return true;
}
