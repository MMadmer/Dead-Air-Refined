////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_level_registry.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife level registry
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrAICore/Navigation/game_graph.h"

#include "alife_switch_order.h"
#include "safe_map_iterator.h"
#include "xrServer_Objects_ALife.h"
#include "xrServerEntities/alife_space.h"
#include "xrEngine/Feel_Touch.h"

class CSE_ALifeDynamicObject;

class CALifeLevelRegistry : public CSafeMapIterator<ALife::_OBJECT_ID, CSE_ALifeDynamicObject>
{
protected:
    using inherited = CSafeMapIterator<ALife::_OBJECT_ID, CSE_ALifeDynamicObject>;

protected:
    GameGraph::_LEVEL_ID m_level_id;
    CALifeSwitchOrder<CSE_ALifeDynamicObject> m_order;

public:
    IC CALifeLevelRegistry(const GameGraph::_LEVEL_ID& level_id);
    IC void add(CSE_ALifeDynamicObject* tpALifeDynamicObject);
    IC void remove(CSE_ALifeDynamicObject* tpALifeDynamicObject, bool no_assert = false);
    // Hands `visit` the objects the distance from the actor calls to go online or offline, then goes on with the round of
    // all the objects of the level, as far as the time lets it.
    template <typename Visit>
    void update(const Visit& visit, const Fvector& actor, float online_distance, float offline_distance,
        bool iterate_as_first_time_next_time);
    IC GameGraph::_LEVEL_ID level_id() const;
    IC CSE_ALifeDynamicObject* object(const ALife::_OBJECT_ID& id, bool no_assert = false) const;
};

#include "alife_level_registry_inline.h"
