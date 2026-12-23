////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_spawn_registry.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife spawn registry
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife_spawn_registry_header.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/graph_abstract.h"
#include "server_entity_wrapper.h"
#include "ai_debug.h"

class CServerEntityWrapper;
class CGameGraph;

class CALifeSpawnRegistry : CRandom
{
public:
    using ARTEFACT_SPAWNS = CGameGraph::LEVEL_POINT_VECTOR;
    using SPAWN_GRAPH = CGraphAbstractSerialize<CServerEntityWrapper*, float, ALife::_SPAWN_ID>;

public:
    using SPAWN_IDS = xr_vector<ALife::_SPAWN_ID>;
    using SPAWN_STORY_IDS = xr_flat_map<ALife::_SPAWN_STORY_ID, ALife::_OBJECT_ID>;
    struct SaveState
    {
        size_t updateWordOffset{};
    };

private:
    CALifeSpawnHeader m_header;
    SPAWN_GRAPH m_spawns;
    ARTEFACT_SPAWNS m_artefact_spawn_positions;
    shared_str m_spawn_name;
    SPAWN_IDS m_spawn_roots;
    SPAWN_IDS m_temp0;
    SPAWN_IDS m_temp1;
    SPAWN_STORY_IDS m_spawn_story_ids;
    xr_vector<u32> m_save_update_words;

private:
    // The spawn file, until the level's cross table is read out of it: nearly all of its hundred megabytes are the tables of
    // every level of the game.
    IReader* m_file{};
    std::unique_ptr<CGameGraph> m_game_graph;

    xr_vector<u8> read_cross_table(u32 level_id);

protected:
    void save_updates(IWriter& stream);
    void load_updates(IReader& stream);
    void build_story_spawns();
    void build_root_spawns();
    void fill_new_spawns_single(SPAWN_GRAPH::CVertex* vertex, xr_vector<ALife::_SPAWN_ID>& spawns,
        ALife::_TIME_ID game_time, xr_vector<ALife::_SPAWN_ID>& objects);
    void fill_new_spawns(SPAWN_GRAPH::CVertex* vertex, xr_vector<ALife::_SPAWN_ID>& spawns, ALife::_TIME_ID game_time,
        xr_vector<ALife::_SPAWN_ID>& objects);
    IC void process_spawns(xr_vector<ALife::_SPAWN_ID>& spawns);
    IC bool redundant(CSE_Abstract& abstract);
    IC bool new_spawn(CSE_Abstract& abstract);
    IC bool enabled_spawn(CSE_Abstract& abstract) const;
    IC bool count_limit(CSE_Abstract& abstract) const;
    IC bool time_limit(CSE_Abstract& abstract, ALife::_TIME_ID game_time) const;
    IC bool spawned_item(CSE_Abstract& abstract, xr_vector<ALife::_SPAWN_ID>& objects) const;
    IC bool spawned_item(SPAWN_GRAPH::CVertex* vertex, xr_vector<ALife::_SPAWN_ID>& objects);
    IC bool object_existance_limit(CSE_Abstract& abstract, xr_vector<ALife::_SPAWN_ID>& objects) const;
    IC bool can_spawn(CSE_Abstract& abstract, ALife::_TIME_ID game_time, xr_vector<ALife::_SPAWN_ID>& objects) const;

public:
    CALifeSpawnRegistry(LPCSTR section);
    virtual ~CALifeSpawnRegistry();
    // XMS: applies module spawn layers (.xspawn) on top of the freshly loaded
    // base graph; runs before the derived indices are rebuilt
    void xms_compose();
    // XMS: re-runs the composer AFTER load - for saves whose mode set only
    // became known once the Lua world was up (legacy saves carry no manifest).
    // The composer skips vertices that already exist, and both derived
    // indices rebuild from scratch, so this is safe to call repeatedly.
    void xms_recompose()
    {
        xms_compose();
        build_story_spawns();
        build_root_spawns();
    }
    virtual void load(IReader& file_stream, xrGUID* save_guid = nullptr);
    virtual void save(IWriter& memory_stream);
    void begin_save(IWriter& memory_stream, SaveState& state);
    bool continue_save(IWriter& memory_stream, SaveState& state, float budget_milliseconds);
    void load(IReader& file_stream, LPCSTR game_name);
    void load(LPCSTR spawn_name);
    void fill_new_spawns(
        xr_vector<ALife::_SPAWN_ID>& spawns, ALife::_TIME_ID game_time, xr_vector<ALife::_SPAWN_ID>& objects);
    IC const CALifeSpawnHeader& header() const;
    IC const SPAWN_GRAPH& spawns() const;
    IC void assign_artefact_position(CSE_ALifeAnomalousZone* anomaly, CSE_ALifeDynamicObject* object) const;
    IC const ALife::_SPAWN_ID& spawn_id(const ALife::_SPAWN_STORY_ID& spawn_story_id) const;
    shared_str const& get_spawn_name() const { return m_spawn_name; }
};

#include "alife_spawn_registry_inline.h"
