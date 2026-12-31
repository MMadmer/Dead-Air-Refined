////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_dynamic_object.cpp
//	Created 	: 27.10.2005
//  Modified 	: 27.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife dynamic object class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/alife_simulator.h"
#include "alife/alife_schedule_registry.h"
#include "alife/alife_graph_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/life_facts.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "xrAICore/Navigation/game_graph.h"
#include "alife/xrServer.h"
#include "xrScriptEngine/script_function.hpp"
#include "base/ai_space.h"
#include "alife/alife_level_registry.h"
#include "alife/alife_simulator_base.h"
#include "alife/alife_switch_manager.h"
#include "alife/IPlayedLevel.h"
#include "base/alife_space.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife_Items.h"

void CSE_ALifeDynamicObject::on_spawn()
{
}

void CSE_ALifeDynamicObject::on_register()
{
    CSE_ALifeObject* object = this;
    while (object->ID_Parent != ALife::_OBJECT_ID(-1))
    {
        object = ai().alife().objects().object(object->ID_Parent);
        VERIFY(object);
    }

    if (!alife().graph().level().object(object->ID, true))
        clear_client_data();
}

void CSE_ALifeDynamicObject::on_before_register() {}

void CSE_ALifeDynamicObject::on_unregister()
{
    static CScriptFunction<void> funct("_G.CSE_ALifeDynamicObject_on_unregister");
    if (funct.find())
        funct(ID);
    played_level()->ForgetMarksOf(ID);
}

void CSE_ALifeDynamicObject::switch_online()
{
    R_ASSERT(!m_bOnline);
    m_bOnline = true;
    alife().add_online(this);
    LifeFacts::Switched(*this, true);
}

void CSE_ALifeDynamicObject::switch_offline()
{
    R_ASSERT(m_bOnline);
    m_bOnline = false;
    alife().remove_online(this);

    clear_client_data();
    LifeFacts::Switched(*this, false);
}

void CSE_ALifeDynamicObject::add_online(const bool& update_registries)
{
    if (!update_registries)
        return;

    alife().scheduled().remove(this);
    alife().graph().remove(this, m_tGraphID, false);
}

void CSE_ALifeDynamicObject::add_offline(const bool& update_registries)
{
    if (!update_registries)
        return;

    alife().scheduled().add(this);
    alife().graph().add(this, m_tGraphID, false);
}

bool CSE_ALifeDynamicObject::synchronize_location()
{
    // m_tNodeID can belong to another level here (an object teleported across levels keeps that
    // level's node), and the current level graph is not its own. The reference build read garbage
    // and survived on x86; on x64 the wild vertex pointer is an access violation, so skip the sync
    // exactly like the invalid-position case.
    if (!ai().level_graph().valid_vertex_position(o_Position) ||
        !ai().level_graph().valid_vertex_id(m_tNodeID) ||
        ai().level_graph().inside(ai().level_graph().vertex(m_tNodeID), o_Position))
        return (true);

    u32 const new_vertex_id = ai().level_graph().vertex(m_tNodeID, o_Position);
    // vertex() answers u32(-1) on a miss; that must not index the graph or the cross table.
    if (!ai().level_graph().valid_vertex_id(new_vertex_id))
        return (true);
    if (!m_bOnline && !ai().level_graph().inside(new_vertex_id, o_Position))
        return (true);

    m_tNodeID = new_vertex_id;
    if (!ai().get_cross_table() || m_tNodeID >= ai().cross_table().header().level_vertex_count())
        return (true);
    GameGraph::_GRAPH_ID tGraphID = ai().cross_table().vertex(m_tNodeID).game_vertex_id();
    if (tGraphID != m_tGraphID)
    {
        if (!m_bOnline)
        {
            Fvector position = o_Position;
            u32 level_vertex_id = m_tNodeID;
            alife().graph().change(this, m_tGraphID, tGraphID);
            if (ai().level_graph().inside(ai().level_graph().vertex(level_vertex_id), position))
            {
                level_vertex_id = m_tNodeID;
                o_Position = position;
            }
        }
        else
        {
            VERIFY(ai().game_graph().vertex(tGraphID)->level_id() == alife().graph().level().level_id());
            m_tGraphID = tGraphID;
        }
    }

    m_fDistance = ai().cross_table().vertex(m_tNodeID).distance();

    return (true);
}

void CSE_ALifeDynamicObject::try_switch_online()
{
    CSE_ALifeSchedulable* schedulable = smart_cast<CSE_ALifeSchedulable*>(this);
    // checking if the abstract monster has just died
    if (schedulable)
    {
        if (!schedulable->need_update(this))
        {
            if (alife().scheduled().object(ID, true))
                alife().scheduled().remove(this);
        }
        else if (!alife().scheduled().object(ID, true))
            alife().scheduled().add(this);
    }

    if (!can_switch_online())
    {
        on_failed_switch_online();
        return;
    }

    if (!can_switch_offline())
    {
        alife().switch_online(this);
        return;
    }

    if (alife().graph().actor()->o_Position.distance_to(o_Position) > alife().online_distance())
    {
        on_failed_switch_online();
        return;
    }

    alife().switch_online(this);
}

void CSE_ALifeDynamicObject::try_switch_offline()
{
    if (!can_switch_offline())
        return;

    if (!can_switch_online())
    {
        alife().switch_offline(this);
        return;
    }

    if (alife().graph().actor()->o_Position.distance_to(o_Position) <= alife().offline_distance())
        return;

    alife().switch_offline(this);
}

bool CSE_ALifeDynamicObject::redundant() const { return (false); }

void CSE_ALifeDynamicObject::clear_client_data()
{
    if (!keep_saved_data_anyway())
        client_data.clear();
}

void CSE_ALifeDynamicObject::on_failed_switch_online() { clear_client_data(); }
