////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_simulator.h
//	Created 	: 25.12.2002
//  Modified 	: 13.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife_update_manager.h"

#pragma warning(push)
#pragma warning(disable : 4005)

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
    IReader const* get_config(shared_str config) const;

private:
    using configs_type = xr_list<std::pair<shared_str, IReader*>>;
    mutable configs_type m_configs_lru;

    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

#pragma warning(pop)

namespace detail
{
// False without a simulator too.
bool object_exists_in_alife_registry(u32 id);
} // namespace detail
