#include "StdAfx.h"
#include "alife/game_sv_base.h"
#include "base/ai_space.h"
#include "alife/alife_graph_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_time_manager.h"
#include "alife/container_rules.h"
#include "alife/held_things.h"
#include "Common/object_broker.h"
#include "object/Level.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_process.hpp"
#include "alife/xrServer.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_level_registry.h"
#include "alife/alife_simulator_base.h"
#include "alife/alife_update_manager.h"
#include "level/loading_screen.h"
#include "xrEngine/env/Weather.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"

u64 g_qwStartGameTime = 12 * 60 * 60 * 1000;
float g_fTimeFactor = 10;

namespace
{
bool simulated() { return ai().get_alife() && ai().alife().initialized(); }
} // namespace

game_sv_GameState::game_sv_GameState(xrServer& server)
    : m_server(server), m_clock_start(Level().timeServer()), m_start_game_time(g_qwStartGameTime),
      m_time_factor(g_fTimeFactor)
{
}

game_sv_GameState::~game_sv_GameState()
{
    delete_data(m_alife_simulator);
    GEnv.ScriptEngine->remove_script_process(ScriptProcessor::Game);
}

void game_sv_GameState::Create(shared_str& options)
{
    auto& scriptEngine = *GEnv.ScriptEngine;
    scriptEngine.remove_script_process(ScriptProcessor::Game);

    string_path path;
    FS.update_path(path, "$game_config$", "script.ltx");
    const CInifile config(path);
    if (config.section_exist("single"))
    {
        const shared_str scripts = READ_IF_EXISTS(&config, r_string, "single", "script", "");
        scriptEngine.add_script_process(ScriptProcessor::Game, scriptEngine.CreateScriptProcess("game", scripts));
    }

    if (strstr(options.c_str(), "/alife"))
        m_alife_simulator = xr_new<CALifeSimulator>(&m_server, &options);
}

void game_sv_GameState::Update()
{
    if (!Level().game)
        return;
    if (CScriptProcess* process = GEnv.ScriptEngine->script_process(ScriptProcessor::Game))
        process->update();
}

void game_sv_GameState::restart_simulator(pcstr saved_game_name)
{
    shared_str& options = *alife().server_command_line();

    delete_data(m_alife_simulator);
    m_server.clear_ids();

    auto& params = g_pGamePersistent->m_game_params;
    xr_strcpy(params.m_game_or_spawn, saved_game_name);
    xr_strcpy(params.m_new_or_load, "load");

    g_pGamePersistent->LoadBegin();
    m_alife_simulator = xr_new<CALifeSimulator>(&m_server, &options);
    g_pGamePersistent->LoadTitle("st_client_synchronising");
    Device.PreCache(g_loading_screen->frames, true);
    g_pGamePersistent->LoadEnd();
}

void game_sv_GameState::OnCreate(u16 eid_who)
{
    if (!ai().get_alife())
        return;

    CSE_Abstract* e_who = m_server.ID_to_entity(eid_who);
    VERIFY(e_who);
    if (!e_who->m_bALifeControl)
        return;

    CSE_ALifeObject* object = smart_cast<CSE_ALifeObject*>(e_who);
    if (!object)
        return;

    object->m_bOnline = true;
    if (object->ID_Parent != 0xffff)
    {
        // The simulation knows a child only of whom it knows, and only a trader's, a box's or a container's.
        CSE_ALifeDynamicObject* parent = ai().alife().objects().object(object->ID_Parent, true);
        if (!parent ||
            !(smart_cast<CSE_ALifeTraderAbstract*>(parent) || smart_cast<CSE_ALifeInventoryBox*>(parent) ||
                item_container::rules(parent->s_name)))
        {
            object->m_bALifeControl = false;
            return;
        }
    }
    alife().create(object);
}

void game_sv_GameState::OnTouch(u16 eid_who, u16 eid_what)
{
    if (!ai().get_alife())
        return;

    CSE_Abstract* e_who = m_server.ID_to_entity(eid_who);
    CSE_Abstract* e_what = m_server.ID_to_entity(eid_what);
    VERIFY(e_who && e_what);

    CSE_ALifeInventoryItem* item = smart_cast<CSE_ALifeInventoryItem*>(e_what);
    CSE_ALifeDynamicObject* holder = smart_cast<CSE_ALifeDynamicObject*>(e_who);
    if (item && holder && ai().alife().graph().level().object(item->base()->ID, true) &&
        ai().alife().objects().object(e_who->ID, true) && ai().alife().objects().object(e_what->ID, true))
        alife().graph().attach(*e_who, item, holder->m_tGraphID, false, false);
}

void game_sv_GameState::OnDetach(u16 eid_who, u16 eid_what)
{
    if (!ai().get_alife())
        return;

    CSE_Abstract* e_who = m_server.ID_to_entity(eid_who);
    CSE_Abstract* e_what = m_server.ID_to_entity(eid_what);
    VERIFY(e_who && e_what);

    CSE_ALifeInventoryItem* item = smart_cast<CSE_ALifeInventoryItem*>(e_what);
    CSE_ALifeDynamicObject* holder = smart_cast<CSE_ALifeDynamicObject*>(e_who);
    if (!item || !holder)
        return;

    if (ai().alife().objects().object(e_who->ID, true) &&
        !ai().alife().graph().level().object(item->base()->ID, true) &&
        ai().alife().objects().object(e_what->ID, true))
    {
        const CSE_ALifeDynamicObject& place = outermost_holder(ai().alife().objects(), *holder);
        alife().graph().detach(*e_who, item, place.m_tGraphID, false, false);
        return;
    }

    if (!ai().alife().objects().object(e_what->ID, true))
    {
        // An item the simulation has never heard of becomes its own where the holder stands.
        const u16 id_parent = item->base()->ID_Parent;
        item->base()->ID_Parent = 0xffff;

        CSE_ALifeDynamicObject* object = smart_cast<CSE_ALifeDynamicObject*>(e_what);
        VERIFY(object);
        const CSE_ALifeDynamicObject& place = outermost_holder(ai().alife().objects(), *holder);
        object->m_tNodeID = place.m_tNodeID;
        object->m_tGraphID = place.m_tGraphID;
        object->m_bALifeControl = true;
        object->m_bOnline = true;
        alife().create(object);
        item->base()->ID_Parent = id_parent;
    }
}

void game_sv_GameState::on_death(CSE_Abstract* e_dest, CSE_Abstract* e_src)
{
    if (CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(e_dest))
    {
        VERIFY(creature->get_killer_id() == ALife::_OBJECT_ID(-1));
        creature->set_killer_id(e_src->ID);
    }

    if (ai().get_alife())
        alife().on_death(e_dest, e_src);
}

ALife::_TIME_ID game_sv_GameState::GetStartGameTime() const
{
    return simulated() ? ai().alife().time_manager().start_game_time() : m_start_game_time;
}

ALife::_TIME_ID game_sv_GameState::GetGameTime() const
{
    if (simulated())
        return ai().alife().time_manager().game_time();
    return m_start_game_time + ALife::_TIME_ID(double(m_time_factor) * double(Level().timeServer() - m_clock_start));
}

float game_sv_GameState::GetGameTimeFactor() const
{
    return simulated() ? ai().alife().time_manager().time_factor() : m_time_factor;
}

void game_sv_GameState::SetGameTimeFactor(float time_factor)
{
    if (simulated())
        alife().time_manager().set_time_factor(time_factor);
    else
        SetGameTimeFactor(GetGameTime(), time_factor);
}

void game_sv_GameState::SetGameTimeFactor(ALife::_TIME_ID game_time, float time_factor)
{
    if (simulated())
    {
        alife().time_manager().set_game_time_factor(game_time, time_factor);
        return;
    }
    m_start_game_time = game_time;
    m_clock_start = Level().timeServer();
    m_time_factor = time_factor;
}

void game_sv_GameState::SetGameTime(ALife::_TIME_ID game_time)
{
    SetGameTimeFactor(game_time, GetGameTimeFactor());
}

void game_sv_GameState::SetUsualTimeFactor(float time_factor)
{
    if (simulated())
        alife().time_manager().set_usual_time_factor(time_factor);
    else
        SetGameTimeFactor(time_factor);
}

void game_sv_GameState::StartClock()
{
    SetUsualTimeFactor(m_time_factor);
    env::services().weather.Reset();
}

void game_sv_GameState::sls_default() { alife().update_switch(); }

shared_str game_sv_GameState::level_name(const shared_str& server_options) const
{
    if (ai().get_alife())
        return alife().level_name();
    string64 name;
    return _GetItem(server_options.c_str(), 0, name, '/');
}
