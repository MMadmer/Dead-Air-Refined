////////////////////////////////////////////////////////////////////////////
//  Module      : alife_simulator_base.h
//  Created     : 25.12.2002
//  Modified    : 12.05.2004
//  Author      : Dmitriy Iassenev
//  Description : ALife Simulator base class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/alife_space.h"
#include "xrAICore/Navigation/game_graph_space.h"
#include "Common/object_interfaces.h"
#include "alife/xms_game.h"

class CSE_ALifeSchedulable;

class xrServer;
class CALifeSimulatorHeader;
class CALifeTimeManager;
class CALifeSpawnRegistry;
class CALifeObjectRegistry;
class CALifeGraphRegistry;
class CALifeScheduleRegistry;
class CALifeStoryRegistry;
class CALifeSmartTerrainRegistry;
class CALifeGroupRegistry;
class CALifeRegistryContainer;

class CSE_Abstract;
class CSE_ALifeObject;
class CSE_ALifeDynamicObject;
class CSE_ALifeGroupAbstract;
class CSE_ALifeCreatureAbstract;

class CALifeSimulatorBase;
namespace XmsGame
{
u32 LateSpawnCompose(CALifeSimulatorBase& sim);
u32 RecomposeAndLateSpawn(CALifeSimulatorBase& sim);
}

class CALifeSimulatorBase : public IPureDestroyableObject
{
    // late spawn composition instantiates module vertices exactly the way
    // spawn_new_spawns does; it needs the protected registries for that
    friend u32 XmsGame::LateSpawnCompose(CALifeSimulatorBase&);
    friend u32 XmsGame::RecomposeAndLateSpawn(CALifeSimulatorBase&);

protected:
    xrServer* m_server;
    CALifeSimulatorHeader* m_header;
    CALifeTimeManager* m_time_manager;
    CALifeSpawnRegistry* m_spawns;
    CALifeObjectRegistry* m_objects;
    CALifeGraphRegistry* m_graph_objects;
    CALifeScheduleRegistry* m_scheduled;
    CALifeStoryRegistry* m_story_objects;
    CALifeSmartTerrainRegistry* m_smart_terrains;
    CALifeGroupRegistry* m_groups;
    CALifeRegistryContainer* m_registry_container;
    bool m_initialized;
    shared_str* m_server_command_line;
    bool m_can_register_objects;
    // temp
    ALife::SCHEDULE_P_VECTOR m_tpaCombatGroups[2];

private:
    // The items that have joined the world since settle_items.
    ALife::OBJECT_VECTOR m_unsettled;

    void take_apart(CSE_ALifeDynamicObject& pair, const shared_str& item, const shared_str& container);
    CSE_ALifeDynamicObject* join(CSE_ALifeDynamicObject& made, bool online);
    void put_out(CSE_ALifeDynamicObject& object, CSE_ALifeDynamicObject& container);

protected:
    CALifeSimulatorHeader& header();
    CALifeTimeManager& time();
    CALifeSpawnRegistry& spawns();
    CALifeObjectRegistry& objects();
    CALifeStoryRegistry& story_objects();
    CALifeSmartTerrainRegistry& smart_terrains();
    CALifeGroupRegistry& groups();
    void can_register_objects(bool value);
    const bool& can_register_objects() const { return m_can_register_objects; }

public:
    CALifeGraphRegistry& graph();
    CALifeScheduleRegistry& scheduled();
    CALifeTimeManager& time_manager();
    CALifeRegistryContainer& registry() const;

public:
    CALifeSimulatorBase(xrServer* server, LPCSTR section);
    virtual ~CALifeSimulatorBase();
    virtual void destroy();
    bool initialized() const { return m_initialized; }
    const CALifeSimulatorHeader& header() const;
    const CALifeTimeManager& time() const;
    const CALifeSpawnRegistry& spawns() const;
    const CALifeObjectRegistry& objects() const;
    const CALifeGraphRegistry& graph() const;
    const CALifeScheduleRegistry& scheduled() const;
    const CALifeStoryRegistry& story_objects() const;
    const CALifeSmartTerrainRegistry& smart_terrains() const;
    const CALifeGroupRegistry& groups() const;
    xrServer& server() const;
    const CALifeTimeManager& time_manager() const;
    shared_str* server_command_line() const;
    template <typename Registry>
    Registry& registry() const; // alife_registry_container.h
protected:
    void unload();
    virtual void reload(LPCSTR section);
    void setup_command_line(shared_str* command_line);
    void assign_death_position(CSE_ALifeCreatureAbstract* tpALifeCreatureAbstract, GameGraph::_GRAPH_ID tGraphID,
        CSE_ALifeSchedulable* tpALifeSchedulable = 0);
    virtual void setup_simulator(CSE_ALifeObject* object) = 0;

public:
    void register_object(CSE_ALifeDynamicObject* object, bool add_object = false);
    void unregister_object(CSE_ALifeDynamicObject* object, bool alife_query = true);
    void release(CSE_Abstract* object, bool alife_query = true);
    void create(
        CSE_ALifeDynamicObject*& object, CSE_ALifeDynamicObject* spawn_object, const ALife::_SPAWN_ID& spawn_id);
    void create(CSE_ALifeObject* object);
    CSE_Abstract* create(CSE_ALifeGroupAbstract* object, CSE_ALifeDynamicObject* j);
    CSE_Abstract* spawn_item(LPCSTR section, const Fvector& position, u32 level_vertex_id,
        GameGraph::_GRAPH_ID game_vertex_id, u16 parent_id, bool registration = true);
    // Looks at every item that has joined the world since the last call, before anybody sees it: a pair written as one
    // item becomes a container and what lies in it (alife/fused_items.h), and what its container takes no more goes to
    // whoever holds the container.
    void settle_items();
    shared_str level_name() const;
    void on_death(CSE_Abstract* killed, CSE_Abstract* killer);
};

#include "alife/alife_simulator_base_inline.h"
