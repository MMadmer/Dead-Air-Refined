// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "alife/far_reader.h"

#include "alife/alife_graph_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_schedule_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_time_manager.h"
#include "alife/offline_leg.h"
#include "alife/xrServer_Objects_ALife_All.h"
#include "base/ai_space.h"
#include "base/clsid_game.h"
#include "base/section_reader.h"

#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/level_graph.h"

using namespace crowd::far_life;

namespace
{
// They are not to be seen when they are real either.
constexpr CLASS_ID unseen[]{CLSID_AI_POLTERGEIST, xray::make_clsid("SM_POLTR")};

constexpr CLASS_ID no_guns[]{
    CLSID_OBJECT_W_KNIFE, CLSID_OBJECT_W_BINOCULAR, xray::make_clsid("WP_KNIFE"), xray::make_clsid("WP_BINOC")};

bool is_here(const CSE_ALifeDynamicObject& object)
{
    const CGameGraph& graph = ai().game_graph();
    return graph.valid_vertex_id(object.m_tGraphID) && graph.vertex(object.m_tGraphID)->level_id() == ai().level_graph().level_id();
}

const CSE_ALifeMonsterAbstract* living(const CSE_ALifeDynamicObject* const object)
{
    const auto* const creature = dynamic_cast<const CSE_ALifeMonsterAbstract*>(object);
    return creature && creature->g_Alive() && !std::ranges::contains(unseen, creature->m_tClassID) ? creature : nullptr;
}

// Metres from one point of the graph to the next; none when they are no neighbours.
float length_between(const GameGraph::_GRAPH_ID from, const GameGraph::_GRAPH_ID to)
{
    const CGameGraph& graph = ai().game_graph();
    CGameGraph::const_iterator edge, end;
    for (graph.begin(from, edge, end); edge != end; ++edge)
        if (graph.value(from, edge) == to)
            return graph.edge_weight(edge);
    return 0;
}

float first_number(const shared_str& section, const pcstr line)
{
    return pSettings->line_exist(section.c_str(), line) ? float(atof(pSettings->r_string(section, line))) : 0;
}
} // namespace

u32 FarReader::discover(u16& after, const u32 most, const std::span<u16> found) const
{
    const auto& all = m_alife.scheduled().objects();
    auto next = after == no_one ? all.begin() : all.upper_bound(after);
    u32 count = 0;
    for (u32 looked_at = 0; next != all.end() && looked_at < most; ++next, ++looked_at)
    {
        after = next->first;
        if (Report report; read(after, report) && report.is_here)
            found[count++] = after;
    }
    if (next == all.end())
        after = no_one;
    return count;
}

bool FarReader::read(const u16 id, Report& report) const
{
    const CSE_ALifeDynamicObject* const object = m_alife.objects().peek(id);
    // Whom a script keeps offline is not to be met.
    if (!object || !is_here(*object) || !object->m_flags.test(CSE_ALifeObject::flSwitchOnline))
        return false;
    const auto* const squad = dynamic_cast<const CSE_ALifeOnlineOfflineGroup*>(object);
    const auto* const alone = squad ? nullptr : living(object);
    if (!squad && (!alone || alone->m_group_id != no_one))
        return false;

    report = {};
    report.id = id;
    report.is_online = object->m_bOnline;
    const auto count = [&](const CSE_ALifeMonsterAbstract* const member) {
        if (member && !report.members++)
            report.kind = dynamic_cast<const CSE_ALifeHumanAbstract*>(member) ? Kind::Person : Kind::Beast;
    };
    if (squad)
        for (const auto& member : squad->squad_members())
            count(living(m_alife.objects().peek(member.first)));
    else
        count(alone);
    report.is_here = report.members;

    Leg& leg = report.leg;
    leg.at = object->o_Position;
    leg.at_node = object->m_tNodeID;
    const OfflineLeg way = squad ? squad->outline() : alone->outline();
    if (!way.walks)
    {
        if (way.ends)
        {
            leg.at = way.end;
            leg.at_node = way.end_node;
        }
        return true;
    }
    const CGameGraph& graph = ai().game_graph();
    if (!graph.valid_vertex_id(way.next) || graph.vertex(way.next)->level_id() != ai().level_graph().level_id())
        return true;
    const auto& next = *graph.vertex(way.next);
    leg.to = way.ends ? way.end : next.level_point();
    leg.to_node = way.ends ? way.end_node : next.level_vertex_id();
    leg.length = length_between(object->m_tGraphID, way.next);
    leg.walked = way.walked;
    leg.pace = way.speed * m_alife.time_manager().time_factor() / m_alife.time_manager().normal_time_factor();
    return true;
}

u16 FarReader::squad_of(const u16 member) const
{
    const auto* const creature = living(m_alife.objects().peek(member));
    return !creature ? no_one : creature->m_group_id != no_one ? creature->m_group_id : member;
}

u32 FarReader::members(const u16 id, const std::span<Member> found) const
{
    const CSE_ALifeDynamicObject* const object = m_alife.objects().peek(id);
    u32 count = 0;
    const auto add = [&](const CSE_ALifeMonsterAbstract* const member) {
        if (member && count < found.size())
            found[count++] = {member->ID, Pastime::Stands, member->o_Position, member->m_tNodeID, member->o_torso.yaw};
    };
    if (const auto* const squad = dynamic_cast<const CSE_ALifeOnlineOfflineGroup*>(object))
        for (const auto& member : squad->squad_members())
            add(living(m_alife.objects().peek(member.first)));
    else
        add(living(object));
    return count;
}

Look FarReader::look(const u16 member) const
{
    Look look;
    const auto* const creature = living(m_alife.objects().peek(member));
    if (!creature)
        return look;
    look.visual = creature->visual_name;
    const shared_str& section = creature->s_name;
    const auto* const person = dynamic_cast<const CSE_ALifeHumanAbstract*>(creature);
    if (!person)
    {
        look.walk = first_number(section, "Velocity_WalkFwdNormal");
        look.run = first_number(section, "Velocity_RunFwdNormal");
        return look;
    }
    look.may_have_torch = 0 != xr_strcmp(person->CommunityName(), "zombied");
    if (pSettings->line_exist(section.c_str(), "movement_speeds"))
    {
        const shared_str speeds = pSettings->r_string(section, "movement_speeds");
        look.walk = first_number(speeds, "free_stand_walk_forward");
        look.stride = first_number(speeds, "danger_stand_walk_forward");
        look.run = first_number(speeds, "free_stand_run_forward");
    }
    // He goes about with his gun, and with a pistol when he has no other.
    constexpr u32 of_pistols = 1;
    for (const u16 child : creature->children)
    {
        const auto* const weapon = dynamic_cast<const CSE_ALifeItemWeapon*>(m_alife.objects().peek(child));
        if (!weapon || std::ranges::contains(no_guns, weapon->m_tClassID) || !pSettings->line_exist(weapon->s_name.c_str(), "animation_slot"))
            continue;
        const u32 slot = pSettings->r_u32(weapon->s_name, "animation_slot");
        if (!look.weapon_slot || slot != of_pistols)
        {
            look.weapon = weapon->visual_name;
            look.weapon_slot = u8(slot);
            // As CWeapon::put_in_hands and the stalkers' weapon bones have it.
            constexpr int one_hand = 1;
            const SectionReader of_him(*pSettings, section), of_weapon(*pSettings, weapon->s_name);
            of_him(look.grip[0], "weapon_bone0");
            of_him(look.grip[1], atoi(of_weapon.text("hand_dependence")) == one_hand ? "weapon_bone2" : "weapon_bone1");
            if (of_weapon.has("position") && of_weapon.has("orientation"))
                of_weapon(look.weapon_place, "position", "orientation");
        }
    }
    return look;
}

u16 FarReader::terrain(const u16 member) const
{
    const auto* const creature = living(m_alife.objects().peek(member));
    return creature ? creature->m_smart_terrain_id : no_one;
}

Fvector FarReader::player() const
{
    const CSE_ALifeCreatureActor* const actor = m_alife.graph().actor();
    return actor->o_Position;
}

float FarReader::online_distance() const { return m_alife.online_distance(); }

xr_vector<FarReader::Fire> FarReader::camp_fires() const
{
    xr_vector<Fire> fires;
    for (const auto& [id, object] : m_alife.objects().objects())
        if (object->m_tClassID == CLSID_Z_CAMPFIRE && is_here(*object))
            fires.push_back({id, object->o_Position});
    return fires;
}
