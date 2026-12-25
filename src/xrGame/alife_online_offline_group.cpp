////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_online_offline_group.cpp
//	Created 	: 25.10.2005
//  Modified 	: 25.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife Online Offline Group class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "alife_object_registry.h"
#include "alife_graph_registry.h"
#include "alife_schedule_registry.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "alife_online_offline_group_brain.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrCore/Memory/Scratch.h"
#include "alife_level_registry.h"
#include "alife_simulator_base.h"
#include "alife_switch_manager.h"
#include "xrServerEntities/alife_movement_manager_holder.h"
#include "xrServerEntities/alife_space.h"
#include "xrServerEntities/xrServer_Object_Base.h"
#include "xrServerEntities/xrServer_Objects_ALife.h"
#include "xrEngine/Feel_Touch.h"

extern void setup_location_types_line(GameGraph::TERRAIN_VECTOR& m_vertex_types, LPCSTR string);

bool CSE_ALifeOnlineOfflineGroup::bfActive() { return (!m_bOnline && !m_members.empty()); }
bool CSE_ALifeOnlineOfflineGroup::need_update(CSE_ALifeDynamicObject* object) { return true; }
void CSE_ALifeOnlineOfflineGroup::update()
{
    if (m_bOnline)
    {
        if (const MEMBER* commander = live_member())
        {
            o_Position = commander->o_Position;
            m_tNodeID = commander->m_tNodeID;
            m_tGraphID = commander->m_tGraphID;
        }
    }
    if (!bfActive())
        return;

    brain().update();

    MEMBERS::iterator I = m_members.begin();
    MEMBERS::iterator E = m_members.end();
    for (; I != E; ++I)
    {
        MEMBER* m = (*I).second;
        m->o_Position = o_Position;
        m->m_tNodeID = m_tNodeID;
        m->m_tGraphID = m_tGraphID;
        m->m_fDistance = m_fDistance;
    }
    return;
}

void CSE_ALifeOnlineOfflineGroup::on_location_change() const { brain().on_location_change(); }
void CSE_ALifeOnlineOfflineGroup::register_member(ALife::_OBJECT_ID member_id)
{
    VERIFY(m_members.find(member_id) == m_members.end());
    // no_assert: a roster id missing from the registry hit THROW2 inside object()
    // before the guard below could run
    CSE_ALifeDynamicObject* object = ai().alife().objects().object(member_id, true);
    CSE_ALifeMonsterAbstract* monster = smart_cast<CSE_ALifeMonsterAbstract*>(object);
    VERIFY(monster);
    // A corrupt or modded save can list a non-monster ID in the roster; the VERIFY above
    // vanishes in release and every line below dereferences the cast result.
    if (!monster)
    {
        Msg("! Squad [%d]: member [%d] (%s) is not a monster, skipped", ID, member_id,
            object ? object->name_replace() : "missing");
        return;
    }
    VERIFY(monster->g_Alive());

    bool empty = m_members.empty();
    if (!object->m_bOnline)
    {
        if (m_bOnline)
        {
            object->switch_online();
            VERIFY(object->ID_Parent == 0xffff);
            alife().graph().level().remove(object);
        }
        else
        {
            alife().graph().remove(object, object->m_tGraphID);
            alife().scheduled().remove(object);
        }
    }
    else
    {
        if (!m_bOnline)
        {
            switch_online();
        }
        VERIFY(object->ID_Parent == 0xffff);
        alife().graph().level().remove(object);
    }
    VERIFY((monster->m_group_id == 0xffff) || (monster->m_group_id == ID));
    monster->m_group_id = ID;
    m_members.insert_or_assign(member_id, monster);

    if (!empty)
        return;

    o_Position = monster->o_Position;
    m_tNodeID = monster->m_tNodeID;
    m_tGraphID = monster->m_tGraphID;
    m_fGoingSpeed = monster->m_fGoingSpeed;
    m_fCurrentLevelGoingSpeed = monster->m_fCurrentLevelGoingSpeed;
    m_flags.set(flUsedAI_Locations, TRUE);
    alife().graph().update(this);
}

void CSE_ALifeOnlineOfflineGroup::unregister_member(ALife::_OBJECT_ID member_id)
{
    CALifeGraphRegistry& graph = alife().graph();

    MEMBERS::iterator I = m_members.find(member_id);
    if (I == m_members.end())
        return;

    // The member may already be gone from the server - the pointer then names freed memory, and
    // updating the graph through it is the reported crash. Strike it from the roster and leave it.
    if (!CSE_Abstract::is_live_object((*I).second))
    {
        Msg("~ Squad [%d]: member [%d] is already released, struck from the roster", ID, member_id);
        m_members.erase(I);
        if (m_members.empty())
            m_flags.set(flUsedAI_Locations, FALSE);
        return;
    }

    VERIFY((*I).second->m_group_id == ID);
    (*I).second->m_group_id = 0xffff;

    graph.update((*I).second);
    alife().scheduled().add((*I).second);
    m_members.erase(I);

    if (m_members.empty())
    {
        m_flags.set(flUsedAI_Locations, FALSE);
    }
}

CSE_ALifeOnlineOfflineGroup::MEMBER* CSE_ALifeOnlineOfflineGroup::live_member() const
{
    for (const auto& it : m_members)
        if (it.second && CSE_Abstract::is_live_object(it.second))
            return it.second;
    return nullptr;
}

CSE_ALifeOnlineOfflineGroup::MEMBER* CSE_ALifeOnlineOfflineGroup::member(ALife::_OBJECT_ID member_id, bool no_assert)
{
    MEMBERS::iterator I = m_members.find(member_id);
    if (I == m_members.end())
    {
        if (!no_assert)
            Msg("! There is no member with id %d in the OnlineOfflineGroup id %d", member_id, ID);
        VERIFY(no_assert);
        return (nullptr);
    }
    return ((*I).second);
}

bool CSE_ALifeOnlineOfflineGroup::synchronize_location()
{
    if (m_bOnline)
    {
        // The first live member; the roster can hold a pointer to a released object.
        MEMBER* member = live_member();
        if (member)
        {
            o_Position = member->o_Position;
            m_tNodeID = member->m_tNodeID;
            m_tGraphID = member->m_tGraphID;
            m_fDistance = member->m_fDistance;
        }
    }

    return (true);
}

// A squad stays online while one of its members is near.
Fvector CSE_ALifeOnlineOfflineGroup::switch_position(const Fvector& actor) const
{
    if (!m_bOnline)
        return o_Position;

    Fvector nearest = o_Position;
    float nearest_distance = flt_max;
    for (const auto& [id, member] : m_members)
    {
        if (!CSE_Abstract::is_live_object(member))
            continue;
        const float distance = member->o_Position.distance_to_sqr(actor);
        if (distance < nearest_distance)
        {
            nearest_distance = distance;
            nearest = member->o_Position;
        }
    }
    return nearest;
}

void CSE_ALifeOnlineOfflineGroup::try_switch_online()
{
    if (m_members.empty())
        return;

    if (!can_switch_online())
        return;

    if (!can_switch_offline())
    {
        inherited1::try_switch_online();
        return;
    }
    MEMBERS::iterator I = m_members.begin();
    MEMBERS::iterator E = m_members.end();
    for (; I != E; ++I)
    {
        VERIFY3((*I).second->g_Alive(), "Incorrect situation : some of the OnlineOffline group members is dead",
            (*I).second->name_replace());
        VERIFY3((*I).second->can_switch_online(),
            "Incorrect situation : some of the OnlineOffline group members cannot be switched online due to their "
            "personal "
            "properties",
            (*I).second->name_replace());
        VERIFY3((*I).second->can_switch_offline(),
            "Incorrect situation : some of the OnlineOffline group members cannot be switched online due to their "
            "personal "
            "properties",
            (*I).second->name_replace());
        if (alife().graph().actor()->o_Position.distance_to((*I).second->o_Position) > alife().online_distance())
        {
            continue;
        }
        inherited1::try_switch_online();
        return;
    }
    on_failed_switch_online();
}

void CSE_ALifeOnlineOfflineGroup::try_switch_offline()
{
    if (m_members.empty())
        return;

    if (!can_switch_offline())
        return;

    if (!can_switch_online())
    {
        alife().switch_offline(this);
        return;
    }

    MEMBERS::iterator I = m_members.begin();
    MEMBERS::iterator E = m_members.end();
    for (; I != E; ++I)
    {
        VERIFY3((*I).second->g_Alive(), "Incorrect situation : some of the OnlineOffline group members is dead",
            (*I).second->name_replace());
        VERIFY3((*I).second->can_switch_offline(),
            "Incorrect situation : some of the OnlineOffline group members cannot be switched online due to their "
            "personal "
            "properties",
            (*I).second->name_replace());
        VERIFY3((*I).second->can_switch_online(),
            "Incorrect situation : some of the OnlineOffline group members cannot be switched online due to their "
            "personal "
            "properties",
            (*I).second->name_replace());

        if (alife().graph().actor()->o_Position.distance_to((*I).second->o_Position) <= alife().offline_distance())
            return;
    }

    alife().switch_offline(this);
}

void CSE_ALifeOnlineOfflineGroup::switch_online()
{
    R_ASSERT(!m_bOnline);
    m_bOnline = true;

    MEMBERS::iterator I = m_members.begin();
    MEMBERS::iterator E = m_members.end();
    for (; I != E; ++I)
    {
        if ((*I).second->m_bOnline == false)
            alife().add_online((*I).second, false);
    }

    alife().scheduled().remove(this);
    alife().graph().remove(this, m_tGraphID, false);
}

void CSE_ALifeOnlineOfflineGroup::switch_offline()
{
    R_ASSERT(m_bOnline);
    m_bOnline = false;

    if (MEMBER* member = live_member())
    {
        // Only an online commander's server location is stale. An offline one already holds its own
        // (possibly another level's) location; syncing it against this level's graph moved it onto
        // this level and into the level registry while the squad still owned it.
        if (member->m_bOnline)
            member->synchronize_location();

        o_Position = member->o_Position;
        m_tNodeID = member->m_tNodeID;
        m_tGraphID = member->m_tGraphID;
        m_fDistance = member->m_fDistance;
    }

    MEMBERS::iterator I = m_members.begin();
    MEMBERS::iterator E = m_members.end();
    for (; I != E; ++I)
    {
        if ((*I).second->m_bOnline == true)
        {
            (*I).second->clear_client_data();
            alife().remove_online((*I).second, false);
        }
    }

    alife().scheduled().add(this);
    alife().graph().add(this, m_tGraphID, false);
}

bool CSE_ALifeOnlineOfflineGroup::redundant() const { return (m_members.empty()); }
void CSE_ALifeOnlineOfflineGroup::notify_on_member_death(MEMBER* member) { unregister_member(member->ID); }
void CSE_ALifeOnlineOfflineGroup::on_before_register()
{
    m_tGraphID = GameGraph::_GRAPH_ID(-1);
    m_flags.set(flUsedAI_Locations, FALSE);
}

void CSE_ALifeOnlineOfflineGroup::on_after_game_load()
{
    if (m_members.empty())
        return;

    const ScratchScope scratch;
    ScratchVector<ALife::_OBJECT_ID> ids(scratch, m_members.size());
    for (const auto& [id, member] : m_members)
    {
        VERIFY(!member);
        ids.push_back(id);
    }

    m_members.clear();

    for (const ALife::_OBJECT_ID id : ids)
        register_member(id);
}

ALife::_OBJECT_ID CSE_ALifeOnlineOfflineGroup::commander_id()
{
    if (!m_members.empty())
        return (*m_members.begin()).first;
    return 0xffff;
}

CSE_ALifeOnlineOfflineGroup::MEMBERS const& CSE_ALifeOnlineOfflineGroup::squad_members() const { return m_members; }
u32 CSE_ALifeOnlineOfflineGroup::npc_count() const { return u32(m_members.size()); }
void CSE_ALifeOnlineOfflineGroup::clear_location_types()
{
    m_tpaTerrain.clear();
    MEMBERS::iterator I = m_members.begin();
    MEMBERS::iterator E = m_members.end();
    for (; I != E; ++I)
    {
        (*I).second->m_tpaTerrain.clear();
    }
}

void CSE_ALifeOnlineOfflineGroup::add_location_type(LPCSTR mask)
{
    setup_location_types_line(m_tpaTerrain, mask);
    MEMBERS::iterator I = m_members.begin();
    MEMBERS::iterator E = m_members.end();
    for (; I != E; ++I)
    {
        setup_location_types_line((*I).second->m_tpaTerrain, mask);
    }
}

void CSE_ALifeOnlineOfflineGroup::force_change_position(Fvector position)
{
    u32 new_level_vertex = ai().level_graph().vertex_id(position);
    GameGraph::_GRAPH_ID new_graph_vertex = ai().cross_table().vertex(new_level_vertex).game_vertex_id();
    o_Position = position;
    m_tNodeID = new_level_vertex;
    if (m_tGraphID != new_graph_vertex)
    {
        alife().graph().change(this, m_tGraphID, new_graph_vertex);
    }

}

void CSE_ALifeOnlineOfflineGroup::on_failed_switch_online()
{
    MEMBERS::const_iterator I = m_members.begin();
    MEMBERS::const_iterator E = m_members.end();
    for (; I != E; ++I)
    {
        (*I).second->clear_client_data();
    }
}
