// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "alife/far_reader.h"

#include "alife/alife_graph_registry.h"
#include "alife/alife_group_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_online_offline_group_brain.h"
#include "alife/alife_schedule_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_time_manager.h"
#include "alife/life_view.h"
#include "alife/offline_leg.h"
#include "alife/xrServer_Objects_ALife_All.h"
#include "base/ai_space.h"
#include "base/clsid_game.h"
#include "base/section_reader.h"

#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrAICore/Navigation/PatrolPath/patrol_point.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrCore/Tuning.h"

namespace FarReading
{
namespace
{
using crowd::far_life::Leg;
using crowd::far_life::Pastime;

static_assert(u8(Pastime::Stands) == u8(life::Show::Stands) && u8(Pastime::Guards) == u8(life::Show::Guards) &&
    u8(Pastime::Walks) == u8(life::Show::Walks) && u8(Pastime::Sits) == u8(life::Show::Sits) &&
    u8(Pastime::Sleeps) == u8(life::Show::Sleeps));

// They are not to be seen when they are real either.
constexpr CLASS_ID unseen[]{CLSID_AI_POLTERGEIST, xray::make_clsid("SM_POLTR")};

constexpr CLASS_ID no_guns[]{
    CLSID_OBJECT_W_KNIFE, CLSID_OBJECT_W_BINOCULAR, xray::make_clsid("WP_KNIFE"), xray::make_clsid("WP_BINOC")};

bool is_here(const CSE_ALifeDynamicObject& object)
{
    const CGameGraph& graph = ai().game_graph();
    return graph.valid_vertex_id(object.m_tGraphID) &&
        graph.vertex(object.m_tGraphID)->level_id() == ai().level_graph().level_id();
}

// Of life::Map::levels.
bool is_here(const life::Map& map, const life::Index level)
{
    return level < map.levels.size() && map.levels[level].id == ai().level_graph().level_id();
}

const CSE_ALifeMonsterAbstract* living(const CSE_ALifeDynamicObject* const object)
{
    const auto* const creature = dynamic_cast<const CSE_ALifeMonsterAbstract*>(object);
    return creature && creature->g_Alive() && !std::ranges::contains(unseen, creature->m_tClassID) ? creature : nullptr;
}

// configs\engine\life_terrains.ltx
struct Walks
{
    u32 seconds_a_point;

    void Read(const Tuning::Section& in)
    {
        in(seconds_a_point, "seconds_a_point", 1);
    }
};
const Tuning::Table<Walks> g_walks{"engine_life_walks"};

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

// ---- where a squad is -----------------------------------------------------------------------------------------------

// The row of a squad the life leads; none of one a script leads, and as long as there is no life. One that was given an
// order through the life is led by the life.
life::Index led_by_life(const CSE_ALifeOnlineOfflineGroup& squad)
{
    const LifeView::World& world = LifeView::Now();
    return world && !IsLedByScript(squad.ID) ? world.state->company_of(squad.ID) : life::none;
}

void put_at(const CSE_ALifeDynamicObject& object, Fvector& place, u32& node)
{
    place = object.o_Position;
    node = object.m_tNodeID;
}

void put_at(const life::Vertex& vertex, Fvector& place, u32& node)
{
    place.set(vertex.x, vertex.y, vertex.z);
    node = vertex.node;
}

// Where a company arrives: at the terrain itself, not at the point of the graph beside it.
bool put_at(const CALifeSimulator& alife, const life::Map& map, const life::Index place, Fvector& at, u32& node)
{
    const auto* const terrain = place < map.places.size() ? alife.objects().peek(map.places[place].object) : nullptr;
    if (terrain)
        put_at(*terrain, at, node);
    return terrain != nullptr;
}

// False when the life has it on another level.
bool leg_of_life(const CALifeSimulator& alife, const CSE_ALifeDynamicObject& squad, const life::Index row, Leg& leg)
{
    const LifeView::World& world = LifeView::Now();
    const life::Map& map = *world.map;
    const life::Company& company = world.state->companies[row];
    // An object goes by itself, and the life hears a little later that it is one no more: until then it is where it was
    // left.
    if (squad.m_bOnline || company.flags & life::Flags::Online)
    {
        put_at(squad, leg.at, leg.at_node);
        return is_here(squad);
    }

    const life::read::Whereabouts where =
        life::read::where(*world.state, map, *world.rules, row, LifeView::Moment());
    if (where.from >= map.vertices.size() || !is_here(map, map.vertices[where.from].level))
        return false;
    const life::Vertex& from = map.vertices[where.from];
    const bool is_walking = where.to < map.vertices.size();
    // It sets out from where the simulation has it, be that a terrain or a point of the graph: there it becomes real.
    if (is_walking && squad.m_tGraphID == where.from)
        put_at(squad, leg.at, leg.at_node);
    else if (is_walking || !put_at(alife, map, where.place, leg.at, leg.at_node))
        put_at(from, leg.at, leg.at_node);

    if (!is_walking || !is_here(map, map.vertices[where.to].level))
        return true;
    const life::Index goal = company.goal;
    const bool ends = goal < map.places.size() && map.places[goal].vertex == where.to;
    if (!ends || !put_at(alife, map, goal, leg.to, leg.to_node))
        put_at(map.vertices[where.to], leg.to, leg.to_node);
    leg.length = where.length;
    leg.walked = where.walked;
    leg.pace = where.pace * alife.time_manager().time_factor();
    return true;
}

// As the simulation moves whoever goes alone or by a script's order.
Leg leg_of(const CALifeSimulator& alife, const CSE_ALifeDynamicObject& object, const OfflineLeg& way)
{
    Leg leg;
    put_at(object, leg.at, leg.at_node);
    if (!way.walks)
    {
        if (way.ends)
        {
            leg.at = way.end;
            leg.at_node = way.end_node;
        }
        return leg;
    }
    const CGameGraph& graph = ai().game_graph();
    if (!graph.valid_vertex_id(way.next) || graph.vertex(way.next)->level_id() != ai().level_graph().level_id())
        return leg;
    const auto& next = *graph.vertex(way.next);
    leg.to = way.ends ? way.end : next.level_point();
    leg.to_node = way.ends ? way.end_node : next.level_vertex_id();
    leg.length = length_between(object.m_tGraphID, way.next);
    leg.walked = way.walked;
    leg.pace = way.speed * alife.time_manager().time_factor() / alife.time_manager().normal_time_factor();
    return leg;
}
} // namespace
} // namespace FarReading

FarReader::FarReader(const CALifeSimulator& alife) : m_alife(alife)
{
    const CPatrolPathStorage* const ways = ai().get_patrol_paths();
    if (!ways)
        return;
    m_ways.reserve(ways->patrol_paths().size());
    for (const auto& [name, way] : ways->patrol_paths())
        m_ways.emplace_back(crc32(name.c_str(), u32(name.size())), name);
    std::ranges::sort(m_ways, {}, &std::pair<u32, shared_str>::first);
}

// Squads the life leads are in no schedule, and whoever goes alone is in no squad: both lists are gone through as one,
// in the order of the numbers.
u32 FarReader::discover(u16& after, const u32 most, const std::span<u16> found) const
{
    using crowd::far_life::no_one;
    using crowd::far_life::Report;
    const auto& squads = m_alife.groups().objects();
    const auto& scheduled = m_alife.scheduled().objects();
    auto squad = after == no_one ? squads.begin() : squads.upper_bound(after);
    auto other = after == no_one ? scheduled.begin() : scheduled.upper_bound(after);
    u32 count = 0;
    for (u32 looked_at = 0; looked_at < most && (squad != squads.end() || other != scheduled.end()); ++looked_at)
    {
        const u16 of_squad = squad != squads.end() ? squad->first : no_one;
        const u16 of_other = other != scheduled.end() ? other->first : no_one;
        after = std::min(of_squad, of_other);
        if (of_squad == after)
            ++squad;
        if (of_other == after)
            ++other;
        if (Report report; read(after, report) && report.is_here && !report.is_online && count < found.size())
            found[count++] = after;
    }
    if (squad == squads.end() && other == scheduled.end())
        after = no_one;
    return count;
}

bool FarReader::read(const u16 id, crowd::far_life::Report& report) const
{
    using namespace FarReading;
    using crowd::far_life::Kind;
    const CSE_ALifeDynamicObject* const object = m_alife.objects().peek(id);
    // Whom a script keeps offline is not to be met.
    if (!object || !object->m_flags.test(CSE_ALifeObject::flSwitchOnline))
        return false;
    const auto* const squad = dynamic_cast<const CSE_ALifeOnlineOfflineGroup*>(object);
    const auto* const alone = squad ? nullptr : living(object);
    if (!squad && (!alone || alone->m_group_id != crowd::far_life::no_one))
        return false;

    report = {};
    if (const life::Index row = squad ? led_by_life(*squad) : life::none; row != life::none)
    {
        if (!leg_of_life(m_alife, *squad, row, report.leg))
            return false;
    }
    else if (is_here(*object))
        report.leg = leg_of(m_alife, *object, squad ? squad->outline() : alone->outline());
    else
        return false;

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
    return true;
}

u16 FarReader::squad_of(const u16 member) const
{
    using namespace FarReading;
    using crowd::far_life::no_one;
    const auto* const creature = living(m_alife.objects().peek(member));
    return !creature ? no_one : creature->m_group_id != no_one ? creature->m_group_id : member;
}

// Where each of them would become real now.
u32 FarReader::members(const u16 id, const std::span<crowd::far_life::Member> found) const
{
    using namespace FarReading;
    crowd::far_life::Report report;
    if (!read(id, report))
        return 0;
    const CSE_ALifeDynamicObject* const object = m_alife.objects().peek(id);
    const auto* const squad = dynamic_cast<const CSE_ALifeOnlineOfflineGroup*>(object);
    const LifeView::World& world = LifeView::Now();
    const life::Company* const company = squad ? LifeView::Squad(id) : nullptr;
    const bool is_led = squad && led_by_life(*squad) != life::none;
    const bool has_place = company && company->way == life::Way::Stays && company->place != life::none &&
        report.leg.rests() && is_here(*world.map, world.map->places[company->place].level);
    // The simulation is a few frames behind the life as a squad comes to another point.
    const bool is_behind = is_led && !report.is_online && !(company->flags & life::Flags::Online) &&
        squad->m_tGraphID != company->vertex;
    Fvector side;
    u32 side_node = Nav::Floor::None;
    float faces = 0;
    const bool fights = is_led && !report.is_online && !is_behind && SideOfFight(*squad, side, side_node, faces);

    u32 count = 0;
    const auto add = [&](const CSE_ALifeMonsterAbstract* const one) {
        if (!one || count >= found.size())
            return;
        crowd::far_life::Member& member = found[count++];
        member = {one->ID, Pastime::Stands, one->o_Position, one->m_tNodeID, one->o_torso.yaw};
        if (is_behind)
        {
            member.appears = report.leg.at;
            member.node = report.leg.at_node;
        }
        else if (fights)
        {
            member.appears = side;
            member.node = side_node;
            member.yaw = faces;
        }
        if (!has_place)
            return;
        if (company->family != life::none8)
            member.pastime = Pastime::Walks;
        else
            sit_down(member, company->place);
    };
    if (squad)
        for (const auto& member : squad->squad_members())
            add(living(m_alife.objects().peek(member.first)));
    else
        add(living(object));
    return count;
}

// What a person of a company that stays at a place of the level is about, and where he has his seat there.
void FarReader::sit_down(crowd::far_life::Member& member, const life::Index place) const
{
    const LifeView::World& world = LifeView::Now();
    const life::Person* const person = LifeView::Person(member.id);
    if (!person || person->activity >= world.rules->activities.size())
        return;
    const life::Activity& does = world.rules->activities[person->activity];
    member.pastime = crowd::far_life::Pastime(does.show);
    member.keeps_dark = !does.lit;
    if (person->seat >= world.map->seats.size())
        return;

    const life::Seat& seat = world.map->seats[person->seat];
    const CLevelGraph& level = ai().level_graph();
    if (seat.place != place || !level.valid_vertex_id(seat.node))
        return;
    member.appears.set(seat.x, seat.y, seat.z);
    member.node = seat.node;
    const u32 node = node_by_now(seat, life::since(LifeView::Moment(), person->from));
    if (node != seat.node && level.valid_vertex_id(node))
    {
        member.appears = level.vertex_position(node);
        member.node = node;
    }
}

// Whoever walks a way has gone on along it: dead_air_x64_life_day.script counts the points by the same time.
u32 FarReader::node_by_now(const life::Seat& seat, const u32 since) const
{
    if (seat.kind == life::SeatKind::Bed)
        return seat.node;
    const auto known = std::ranges::lower_bound(m_ways, seat.name, {}, &std::pair<u32, shared_str>::first);
    const CPatrolPathStorage* const ways = ai().get_patrol_paths();
    if (!ways || known == m_ways.end() || known->first != seat.name)
        return seat.node;
    const CPatrolPath* const way = ways->path(known->second, true);
    const u32 points = way ? way->vertex_count() : 0;
    const auto* const point = points ? way->vertex(since / FarReading::g_walks->seconds_a_point % points) : nullptr;
    return point ? point->data().level_vertex_id() : seat.node;
}

crowd::far_life::Look FarReader::look(const u16 member) const
{
    using namespace FarReading;
    crowd::far_life::Look look;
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
    const LifeView::World& world = LifeView::Now();
    const u8 community = world ? world.rules->community_named(person->CommunityName()) : life::none8;
    look.may_have_torch = community == life::none8 || world.rules->communities[community].lamps;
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
        if (!weapon || std::ranges::contains(no_guns, weapon->m_tClassID) ||
            !pSettings->line_exist(weapon->s_name.c_str(), "animation_slot"))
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

Fvector FarReader::player() const
{
    const CSE_ALifeCreatureActor* const actor = m_alife.graph().actor();
    return actor->o_Position;
}

float FarReader::online_distance() const { return m_alife.online_distance(); }

xr_vector<FarReader::Fire> FarReader::camp_fires() const
{
    using namespace FarReading;
    xr_vector<Fire> fires;
    for (const auto& [id, object] : m_alife.objects().objects())
        if (object->m_tClassID == CLSID_Z_CAMPFIRE && is_here(*object))
            fires.push_back({id, object->o_Position});
    return fires;
}
