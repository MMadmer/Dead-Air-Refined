////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_simulator.h
//	Created 	: 25.12.2002
//  Modified 	: 13.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife/alife_update_manager.h"
#include "xrCommon/xr_unordered_map.h"

class CSE_ALifeMonsterAbstract;
class CSE_ALifeObject;
class CSE_ALifeSchedulable;
class xrServer;

class CALifeSimulator : public CALifeUpdateManager
{
protected:
    virtual void setup_simulator(CSE_ALifeObject* object);
    virtual void reload(LPCSTR section);

public:
    CALifeSimulator(xrServer* server, shared_str* command_line);
    virtual ~CALifeSimulator();
    virtual void destroy();
    void kill_entity(CSE_ALifeMonsterAbstract* monster, const GameGraph::_GRAPH_ID& game_vertex_id,
        CSE_ALifeSchedulable* schedulable);
    // The text of a file of the game's configs, null when there is none. The simulator reads a file once, however many
    // objects name it.
    shared_str get_config(const shared_str& config) const;
    static shared_str read_config(const shared_str& config);

private:
    mutable xr_unordered_map<shared_str, shared_str> m_configs;

    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

namespace detail
{
// False without a simulator too.
bool object_exists_in_alife_registry(u32 id);
} // namespace detail
