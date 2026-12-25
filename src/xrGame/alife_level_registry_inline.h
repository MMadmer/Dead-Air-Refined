////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_level_registry_inline.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife level registry inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "ai_space.h"
#include "alife_switch_order.h"
#include "safe_map_iterator.h"
#include "xrServerEntities/alife_space.h"
#include "xrServerEntities/xrServer_Object_Base.h"
#include "xrServerEntities/xrServer_Objects_ALife.h"

#ifdef DEBUG
#include "ai_debug.h"
#endif

IC CALifeLevelRegistry::CALifeLevelRegistry(const GameGraph::_LEVEL_ID& level_id) { m_level_id = level_id; }
IC GameGraph::_LEVEL_ID CALifeLevelRegistry::level_id() const { return (m_level_id); }
IC void CALifeLevelRegistry::add(CSE_ALifeDynamicObject* object)
{
    // an invalid graph vertex from a save meant an OOB read right below; the object just
    // stays off this level's registry
    if (!ai().game_graph().valid_vertex_id(object->m_tGraphID))
    {
        Msg("! Level registry: object [%s] section[%s] id[%d] carries graph vertex %u of %u total - not registered",
            object->name_replace(), object->s_name.c_str(), object->ID, u32(object->m_tGraphID),
            u32(ai().game_graph().header().vertex_count()));
        return;
    }

    if (ai().game_graph().vertex(object->m_tGraphID)->level_id() != level_id())
        return;

    // a duplicate id would THROW2 -> std::terminate inside inherited::add; tolerate the
    // re-add at the single entry point instead
    if (objects().find(object->ID) != objects().end())
    {
        Msg("! Level registry: object [%s] section[%s] id[%d] already registered - repeat skipped",
            object->name_replace(), object->s_name.c_str(), object->ID);
        return;
    }

#ifdef DEBUG
    if (psAI_Flags.test(aiALife))
    {
        Msg("[LSS] adding object [%s][%d] to current level", object->name_replace(), object->ID);
    }
#endif
    inherited::add(object->ID, object);
    m_order.add(object->ID, object, object->o_Position, object->m_bOnline);
}

IC void CALifeLevelRegistry::remove(CSE_ALifeDynamicObject* object, bool no_assert)
{
#ifdef DEBUG
    if (psAI_Flags.test(aiALife))
    {
        Msg("[LSS] removing object [%s][%d] from current level", object->name_replace(), object->ID);
    }
#endif
    inherited::remove(object->ID, no_assert);
    m_order.remove(object->ID);
}

template <typename Visit>
void CALifeLevelRegistry::update(const Visit& visit, const Fvector& actor, float online_distance,
    float offline_distance, bool iterate_as_first_time_next_time)
{
    // The visit may take any object out of the registry, the visited one too.
    const auto visit_and_see = [&](ALife::_OBJECT_ID id, CSE_ALifeDynamicObject* object) {
        visit(object);
        if (const CSE_ALifeDynamicObject* seen = m_order.object(id))
            m_order.see(id, seen->switch_position(actor), seen->m_bOnline);
    };

    // A crowd the actor comes to takes half of the time at most: the round of all the objects goes on.
    start_timer();
    const float time_limit = m_first_update || CTimerBase::FrameClockActive() ? flt_max : m_max_process_time * .5f;
    for (const auto& due : m_order.find(actor, online_distance, offline_distance))
    {
        CSE_ALifeDynamicObject* object = m_order.object(due.id);
        if (!object)
            continue;
        m_order.asked(due.id);
        visit_and_see(due.id, object);
        if (m_timer.GetElapsed_sec() >= time_limit)
            break;
    }

    struct Round
    {
        const decltype(visit_and_see)& visit;

        bool operator()(_iterator& i, u64 cycle_count, bool) const
        {
            if (i->second->m_switch_counter == cycle_count)
                return false;
            i->second->m_switch_counter = cycle_count;
            return true;
        }

        void operator()(_iterator& i, u64) const { visit(i->first, i->second); }
    };
    go_on(Round{visit_and_see}, iterate_as_first_time_next_time);
}

IC CSE_ALifeDynamicObject* CALifeLevelRegistry::object(const ALife::_OBJECT_ID& id, bool no_assert) const
{
    _REGISTRY::const_iterator I = objects().find(id);
    if (I == objects().end())
    {
        THROW2(no_assert, "The spesified object hasn't been found in the current level!");
        return (nullptr);
    }
    return ((*I).second);
}
