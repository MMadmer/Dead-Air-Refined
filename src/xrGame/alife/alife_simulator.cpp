////////////////////////////////////////////////////////////////////////////
//  Module      : alife_simulator.cpp
//  Created     : 25.12.2002
//  Modified    : 13.05.2004
//  Author      : Dmitriy Iassenev
//  Description : ALife Simulator
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "alife/alife_simulator.h"
#include "alife/xrServer_Objects_ALife.h"
#include "base/ai_space.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrScriptEngine/script_engine.hpp"
#include "alife/alife_object_registry.h"
#include "alife/alife_graph_registry.h"
#include "alife/alife_schedule_registry.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "xrEngine/XR_IOConsole.h"
#include "alife/alife_simulator_base.h"
#include "alife/xrServer.h"
#include "base/alife_space.h"
#include "base/named_function.h"
#include "alife/xrServer_Object_Base.h"

LPCSTR alife_section = "alife";

CALifeSimulator::CALifeSimulator(xrServer* server, shared_str* command_line)
    : CALifeUpdateManager(server, alife_section)
{
    // XXX: why do we need to reinitialize script engine?
    if (!strstr(Core.Params, "-keep_lua"))
    {
        ai().RestartScriptEngine();
    }

    ai().set_alife(this);

    setup_command_line(command_line);

    using params = IGame_Persistent::params;
    params& p = g_pGamePersistent->m_game_params;

    R_ASSERT2(xr_strlen(p.m_game_or_spawn) && !xr_strcmp(p.m_alife, "alife") && !xr_strcmp(p.m_game_type, "single"),
        "Invalid server options!");

    string256 temp;
    xr_strcpy(temp, p.m_game_or_spawn);
    xr_strcat(temp, "/");
    xr_strcat(temp, p.m_game_type);
    xr_strcat(temp, "/");
    xr_strcat(temp, p.m_alife);
    *command_line = temp;

    const bool isNewGame = !xr_strcmp(p.m_new_or_load, "new");

    // what the screen of a new game asked for is no answer of a save
    luabind::functor<void> functor;
    if (GEnv.ScriptEngine->functor("dead_air_x64_new_game.begin", functor))
        functor(isNewGame);

    LPCSTR start_game_callback = pSettings->r_string(alife_section, "start_game_callback");
    if (GEnv.ScriptEngine->functor(start_game_callback, functor))
        functor(isNewGame);
    else
        tell_missing_function(start_game_callback, "[alife] start_game_callback");

    load(p.m_game_or_spawn, !xr_strcmp(p.m_new_or_load, "load") ? false : true, !xr_strcmp(p.m_new_or_load, "new"));
}

CALifeSimulator::~CALifeSimulator()
{
    VERIFY(!ai().get_alife());
}

void CALifeSimulator::kill_entity(
    CSE_ALifeMonsterAbstract* monster, const GameGraph::_GRAPH_ID& game_vertex_id, CSE_ALifeSchedulable* schedulable)
{
    VERIFY(monster->g_Alive());

    const GameGraph::_GRAPH_ID was_at = monster->m_tGraphID;
    assign_death_position(monster, game_vertex_id, schedulable);
    R_ASSERT(monster->children.empty());
    scheduled().remove(monster);
    if (monster->m_tGraphID != was_at)
    {
        graph().remove(monster, was_at);
        graph().add(monster, monster->m_tGraphID);
    }
}

void CALifeSimulator::destroy()
{
    //  validate                    ();
    CALifeUpdateManager::destroy();
    VERIFY(ai().get_alife());
    ai().set_alife(nullptr);
}

void CALifeSimulator::setup_simulator(CSE_ALifeObject* object)
{
    object->m_alife_simulator = this;
}

void CALifeSimulator::reload(LPCSTR section) { CALifeUpdateManager::reload(section); }

shared_str CALifeSimulator::get_config(const shared_str& config) const
{
    if (const auto known = m_configs.find(config); known != m_configs.end())
        return known->second;

    shared_str text = read_config(config);
    if (text)
        m_configs.emplace(config, text);
    return text;
}

shared_str CALifeSimulator::read_config(const shared_str& config)
{
    string_path file_name;
    FS.update_path(file_name, "$game_config$", config.c_str());
    IReader* reader = FS.exist(file_name) ? FS.r_open(file_name) : nullptr;
    if (!reader)
        return {};

    const xr_string text(static_cast<pcstr>(reader->pointer()), reader->length());
    FS.r_close(reader);
    return text.c_str();
}

namespace detail
{
bool object_exists_in_alife_registry(u32 id)
{
    if (ai().get_alife())
    {
        return ai().alife().objects().object((ALife::_OBJECT_ID)id, true) != nullptr;
    }
    return false;
}

} // detail
