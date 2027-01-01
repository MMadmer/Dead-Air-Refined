////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_online_offline_group.cpp
//	Created 	: 25.10.2005
//  Modified 	: 25.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife Online Offline Group class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "alife/alife_simulator.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_graph_registry.h"
#include "alife/alife_schedule_registry.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "alife/alife_online_offline_group_brain.h"
#include "alife/life_facts.h"
#include "alife/life_view.h"
#include "alife/offline_leg.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrCore/Memory/Scratch.h"
#include "alife/alife_level_registry.h"
#include "alife/alife_simulator_base.h"
#include "alife/alife_switch_manager.h"
#include "alife/alife_movement_manager_holder.h"
#include "base/alife_space.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "xrCore/Tuning.h"

extern void setup_location_types_line(GameGraph::TERRAIN_VECTOR& m_vertex_types, LPCSTR string);

namespace SquadRoster
{
namespace
{
// Whoever is in a squad moves with it and is in no registry of his own.
void take_along(const CSE_ALifeOnlineOfflineGroup& squad, CSE_ALifeMonsterAbstract& member)
{
    member.o_Position = squad.o_Position;
    member.m_tNodeID = squad.m_tNodeID;
    member.m_tGraphID = squad.m_tGraphID;
    member.m_fDistance = squad.m_fDistance;
}

// The life knows people by their names, and of a pack how many are in it.
void tell_of_member(const CSE_ALifeOnlineOfflineGroup& squad, CSE_ALifeMonsterAbstract& member, const u16 now_in)
{
    if (smart_cast<CSE_ALifeHumanAbstract*>(&member))
        LifeFacts::Tell(life::fact::Member{ member.ID, now_in });
    else
        LifeFacts::Tell(life::fact::Pack{ squad.ID, u8(std::min(squad.squad_members().size(), size_t(u8(-1)))) });
}
} // namespace
} // namespace SquadRoster

void StandAt(CSE_ALifeOnlineOfflineGroup& squad, const GameGraph::_GRAPH_ID vertex, const u32 node, const Fvector& place)
{
    VERIFY(!squad.m_bOnline);
    squad.o_Position = place; // the registry of the level takes it as it is
    squad.alife().graph().change(&squad, squad.m_tGraphID, vertex);
    squad.m_tNodeID = node;
    squad.o_Position = place;
    for (const auto& [id, member] : squad.squad_members())
    {
        if (!CSE_Abstract::is_live_object(member))
            continue;
        SquadRoster::take_along(squad, *member);
        member->m_tNextGraphID = squad.m_tGraphID;
    }
    squad.on_location_change();
}

namespace
{
// configs\engine\squad_places.ltx
struct SquadInFight
{
    float from_middle;
    std::array<float, life::Fight::most / 2> beside;

    void Read(const Tuning::Section& in)
    {
        in(from_middle, "from_middle");
        in(beside, "beside");
    }
};
const Tuning::Table<SquadInFight> g_squad_in_fight{"engine_squad_in_fight"};
} // namespace

bool SideOfFight(const CSE_ALifeOnlineOfflineGroup& squad, Fvector& place, u32& node, float& yaw)
{
    const LifeView::World& world = LifeView::Now();
    const life::Index row = world ? world.state->company_of(squad.ID) : life::none;
    const CLevelGraph& level = ai().level_graph();
    if (row == life::none || !level.valid_vertex_id(squad.m_tNodeID))
        return false;
    for (const life::Fight& fight : world.state->fights)
        for (u32 side = 0; side < 2; ++side)
        {
            const auto& companies = fight.sides[side];
            const size_t at = size_t(std::ranges::find(companies, row) - std::begin(companies));
            if (at >= std::size(companies))
                continue;
            // Both sides know the direction by the number of the fight.
            const float heading = float(fight.key % 8) * PI_DIV_4 + float(side) * PI + g_squad_in_fight->beside[at];
            const Fvector middle = level.vertex_position(squad.m_tNodeID);
            const Fvector goal = Fvector().mad(middle, Fvector().setHP(heading, 0.f), g_squad_in_fight->from_middle);
            node = squad.m_tNodeID;
            level.farthest_vertex_in_direction(squad.m_tNodeID, middle, goal, node, nullptr);
            place = level.vertex_position(node);
            yaw = angle_normalize_signed(heading + PI);
            return true;
        }
    return false;
}

bool CSE_ALifeOnlineOfflineGroup::bfActive() { return (!m_bOnline && !m_members.empty()); }
// One the life leads stands where it was told to (StandAt): only a squad a script leads walks step by step.
bool CSE_ALifeOnlineOfflineGroup::need_update(CSE_ALifeDynamicObject*) { return brain().led_by_script(); }
void CSE_ALifeOnlineOfflineGroup::update()
{
    if (m_bOnline)
    {
        if (const MEMBER* commander = live_member())
        {
            const bool elsewhere = m_tGraphID != commander->m_tGraphID;
            o_Position = commander->o_Position;
            m_tNodeID = commander->m_tNodeID;
            m_tGraphID = commander->m_tGraphID;
            if (elsewhere)
                on_location_change();
        }
    }
    if (!bfActive())
        return;

    brain().update();

    for (const auto& [id, member] : m_members)
        SquadRoster::take_along(*this, *member);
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
    SquadRoster::tell_of_member(*this, *monster, ID);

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
            leave_graph();
        return;
    }

    MEMBER* const member = I->second;
    VERIFY(member->m_group_id == ID);
    member->m_group_id = 0xffff;

    graph.update(member);
    alife().scheduled().add(member);
    m_members.erase(I);
    SquadRoster::tell_of_member(*this, *member, 0xffff);

    if (m_members.empty())
        leave_graph();
}

// Without the flag the registry takes nobody out: whoever is released later would be left at his point as a dead pointer.
void CSE_ALifeOnlineOfflineGroup::leave_graph()
{
    if (!m_bOnline)
        alife().graph().remove(this, m_tGraphID, false);
    m_flags.set(flUsedAI_Locations, FALSE);
}

CSE_ALifeOnlineOfflineGroup::MEMBER* CSE_ALifeOnlineOfflineGroup::live_member() const
{
    for (const auto& it : m_members)
        if (it.second && CSE_Abstract::is_live_object(it.second))
            return it.second;
    return nullptr;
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

    if (!brain().may_go_online())
        return;

    if (!brain().may_go_offline())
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

    if (!brain().may_go_offline())
        return;

    if (!brain().may_go_online())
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
    Fvector side;
    u32 side_node = m_tNodeID;
    float faces = 0.f;
    const bool fights = SideOfFight(*this, side, side_node, faces);
    m_bOnline = true;

    for (const auto& [id, member] : m_members)
    {
        if (member->m_bOnline)
            continue;
        if (fights)
        {
            member->o_Position = side;
            member->m_tNodeID = side_node;
            member->m_tGraphID = ai().cross_table().vertex(side_node).game_vertex_id();
            member->o_torso.yaw = faces;
        }
        alife().add_online(member, false);
    }

    alife().scheduled().remove(this);
    alife().graph().remove(this, m_tGraphID, false);
    LifeFacts::Switched(*this, true);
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
    LifeFacts::Switched(*this, false);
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
OfflineLeg CSE_ALifeOnlineOfflineGroup::outline() const { return std::as_const(*m_brain).leg(); }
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
    if (!m_bOnline && !m_members.empty())
    {
        StandAt(*this, new_graph_vertex, new_level_vertex, position);
        if (!brain().led_by_script())
            LifeFacts::Moved(*this);
        return;
    }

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
