////////////////////////////////////////////////////////////////////////////
//  Module      : ai_space.h
//  Created     : 12.11.2003
//  Modified    : 12.11.2003
//  Author      : Dmitriy Iassenev
//  Description : AI space class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrAICore/Navigation/graph_engine.h"
#include "alife/ef_storage.h"
#include "base/ai_space.h"
#include "creature/cover_manager.h"
#include "xrScriptEngine/script_engine.hpp"
#include "base/object_factory.h"
#include "alife/alife_simulator.h"
#include "object/moving_objects.h"
#include "creature/doors_manager.h"
#include "alife/xms_world.h"
#include "level/crowd_level.h"
#include "run/life_far.h"
#include "run/life_game.h"
#include "script/effects_script.h"

CAI_Space* g_ai_space;

CAI_Space& CAI_Space::GetInstance()
{
    if (!g_ai_space)
    {
        g_ai_space = xr_new<CAI_Space>();
        g_ai_space->init();
    }
    return *g_ai_space;
}

void CAI_Space::init()
{
    R_ASSERT(!m_inited);

    AISpaceBase::Initialize();

    m_ef_storage = xr_make_unique<CEF_Storage>();
    m_cover_manager = xr_make_unique<CCoverManager>();
    m_moving_objects = xr_make_unique<::moving_objects>();

    VERIFY(!GEnv.ScriptEngine);
    GEnv.ScriptEngine = xr_new<CScriptEngine>();
    RestartScriptEngine();

    m_inited = true;
}

CAI_Space::~CAI_Space()
{
    if (GEnv.ScriptEngine != nullptr)
    {
        m_events_notifier.FireEvent(EVENT_SCRIPT_ENGINE_RESET);
        EffectsScript::Reset();
    }

    unload();
    xr_delete(GEnv.ScriptEngine); // XXX: wrapped into try..catch(...) in vanilla source
}

void CAI_Space::RegisterScriptClasses()
{
    string_path S;
    FS.update_path(S, "$game_config$", "script.ltx");
    CInifile* l_tpIniFile = xr_new<CInifile>(S);
    R_ASSERT(l_tpIniFile);
    if (!l_tpIniFile->section_exist("common"))
    {
        xr_delete(l_tpIniFile);
        return;
    }
    shared_str registrators = READ_IF_EXISTS(l_tpIniFile, r_string, "common", "class_registrators", "");
    xr_delete(l_tpIniFile);
    u32 registratorCount = _GetItemCount(registrators.c_str());
    string256 I;
    for (u32 i = 0; i < registratorCount; i++)
    {
        _GetItem(registrators.c_str(), i, I);
        luabind::functor<void> result;
        if (!GEnv.ScriptEngine->functor(I, result))
        {
            GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Cannot load class registrator %s!", I);
            continue;
        }
        result(const_cast<CObjectFactory*>(&object_factory()));
    }
}

void CAI_Space::LoadCommonScripts()
{
    string_path S;
    FS.update_path(S, "$game_config$", "script.ltx");
    CInifile* l_tpIniFile = xr_new<CInifile>(S);
    R_ASSERT(l_tpIniFile);
    if (!l_tpIniFile->section_exist("common"))
    {
        xr_delete(l_tpIniFile);
        return;
    }
    if (l_tpIniFile->line_exist("common", "script"))
    {
        shared_str scriptString = l_tpIniFile->r_string("common", "script");
        u32 scriptCount = _GetItemCount(scriptString.c_str());
        string256 scriptName;
        for (u32 i = 0; i < scriptCount; i++)
        {
            _GetItem(scriptString.c_str(), i, scriptName);
            GEnv.ScriptEngine->load_file(scriptName, CScriptEngine::GlobalNamespace);
        }
    }
    xr_delete(l_tpIniFile);
}

void CAI_Space::SetupScriptEngine()
{
    GEnv.ScriptEngine->init(xray::script_export::node::export_all, true);
    RegisterScriptClasses();
    object_factory().register_script();
    g_object_factory->register_module_classes();
    LoadCommonScripts();

    g_object_factory->init_spawn_data();
}

void CAI_Space::RestartScriptEngine()
{
    if (GEnv.ScriptEngine != nullptr)
    {
        m_events_notifier.FireEvent(EVENT_SCRIPT_ENGINE_RESET);
        EffectsScript::Reset();
    }

    SetupScriptEngine();

    if (GEnv.ScriptEngine != nullptr)
    {
        m_events_notifier.FireEvent(EVENT_SCRIPT_ENGINE_STARTED);
    }
}

void CAI_Space::load(LPCSTR level_name)
{
    VERIFY(m_game_graph);

    unload(true);

    AISpaceBase::Load(level_name);
    // waypoint paths modules drew for this level join the shipped ones, now that there
    // is a navmesh to snap their points to (XMS world, [path:*] in the spawn layers)
    XmsWorld::RegisterModulePaths(level_name);
    m_cover_manager->compute_static_cover();
    m_moving_objects->on_level_load();

    m_doors_manager.reset(xr_new<::doors::manager>(level_graph().header().box()));
    CrowdLevel::Enter();
}

void CAI_Space::unload(bool reload)
{
    FarLifeGame::Leave();
    // (A level that comes up after a load finds what was read out of the save.)
    if (!reload)
        LifeGame::End();
    CrowdLevel::Leave();
    GEnv.ScriptEngine->unload();
    m_doors_manager.reset(nullptr);
    AISpaceBase::Unload(reload);
}

void CAI_Space::set_alife(CALifeSimulator* alife_simulator)
{
    VERIFY((!m_alife_simulator && alife_simulator) || (m_alife_simulator && !alife_simulator));
    m_alife_simulator = alife_simulator;

    VERIFY(!alife_simulator || !m_game_graph);
    if (alife_simulator)
        return;
    SetGameGraph(nullptr);
}

bool CAI_Space::Unsubscribe(CEventNotifierCallback::CID cid, EEventID event_id)
{
    return m_events_notifier.UnregisterCallback(cid, event_id);
}
