// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/life_map.h"

#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_smart_terrain_registry.h"
#include "alife/life_evidence.h"
#include "alife/life_seats.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrCore/LocatorAPI.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/Tuning.h"
#include "xrCore/xr_ini.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace LifeMap
{
namespace
{
using life::Index;
using life::none;
using life::SeatKind;
namespace Kinds = life::Kinds;

// configs\engine\life_terrains.ltx
struct Terrains
{
    float stands_at, receives, bears, watches;
    Fvector2 between_levels;
    u32 as_hard;

    void Read(const Tuning::Section& in)
    {
        in(stands_at, "stands_at", 0);
        in(receives, "receives", 0);
        in(bears, "bears", 0);
        in(watches, "watches", 0);
        in(between_levels, "between_levels", 1, 65534);
        in(as_hard, "as_hard");
    }
};
const Tuning::Table<Terrains> g_terrains{"engine_life_terrains"};

Index nearest(const life::Map& map, const Index level, const Fvector& position, const float reach)
{
    if (level >= map.levels.size())
        return none;
    const life::Level& here = map.levels[level];
    float best = reach * reach;
    Index found = none;
    for (u32 i = here.first_place, end = i + here.places; i < end; ++i)
    {
        const life::Place& place = map.places[i];
        const float distance = position.distance_to_sqr(Fvector{ place.x, place.y, place.z });
        if (distance < best)
        {
            best = distance;
            found = Index(i);
        }
    }
    return found;
}

class Builder
{
public:
    explicit Builder(const life::Rules& rules) : m_rules(rules), m_alife(ai().alife()) {}

    std::shared_ptr<const life::Map> run()
    {
        read_graph();
        read_terrains();
        read_marks();
        m_map.finish(m_team);

        // Whoever and whatever is found by a name from here on.
        look_at_objects();
        give_sources();
        find_outposts();
        find_undergrounds();
        weigh_levels();
        measure_from_centre();
        return std::make_shared<const life::Map>(std::move(m_map));
    }

private:
    const life::Rules& m_rules;
    const CALifeSimulator& m_alife;
    Workers m_team;
    life::Map m_map;
    xr_vector<CSE_ALifeSmartZone*> m_terrains; // of the places
    xr_vector<Index> m_passages;               // places by the ways out of the levels

    static u16 metres(const float length) { return u16(std::clamp<long>(std::lround(length), 1, 0xfffe)); }

    Index level_of(const u32 vertex) const
    {
        return vertex < m_map.vertices.size() ? m_map.vertices[vertex].level : none;
    }

    // What data say of a place outright is not added to.
    bool may_add(const size_t place) const { return !LifeEvidence::SaysItsKinds(*m_terrains[place]); }
    void add(const Index place, const u32 kinds)
    {
        if (place != none && may_add(place))
            m_map.places[place].kinds = u16(m_map.places[place].kinds | kinds);
    }

    // ---- the graph --------------------------------------------------------------------------------------------------

    void read_graph()
    {
        const CGameGraph& graph = ai().game_graph();
        xr_vector<Index> levels(256, none); // by the graph's number
        for (const auto& [id, level] : graph.header().levels())
        {
            levels[id] = Index(m_map.levels.size());
            life::Level& row = m_map.levels.emplace_back();
            row.name = level.name().c_str();
            row.id = id;
        }

        const u32 count = graph.header().vertex_count();
        m_map.vertices.resize(count);
        for (u32 i = 0; i < count; ++i)
        {
            const CGameGraph::CGameVertex& from = *graph.vertex(i);
            life::Vertex& vertex = m_map.vertices[i];
            vertex.level = levels[from.level_id()];
            vertex.x = from.level_point().x;
            vertex.y = from.level_point().y;
            vertex.z = from.level_point().z;
            vertex.node = from.level_vertex_id();
            vertex.first_edge = u32(m_map.edges.size());
            CGameGraph::const_iterator edge, end;
            graph.begin(i, edge, end);
            for (; edge != end; ++edge)
            {
                const u32 to = edge->vertex_id();
                if (to >= count || to == i)
                    continue;
                const bool leaves = graph.vertex(to)->level_id() != from.level_id();
                m_map.edges.push_back({ Index(to),
                    metres(leaves ? std::clamp(edge->distance(),
                        g_terrains->between_levels.x, g_terrains->between_levels.y) : edge->distance()) });
            }
            vertex.edges = u16(m_map.edges.size() - vertex.first_edge);
        }
    }

    // ---- the terrains -----------------------------------------------------------------------------------------------

    Index region_named(const xr_string& name)
    {
        const auto known = std::ranges::find(m_map.regions, name, &life::Region::name);
        if (known != m_map.regions.end())
            return Index(known - m_map.regions.begin());
        m_map.regions.push_back({ name });
        return Index(m_map.regions.size() - 1);
    }

    void read_terrains()
    {
        // Those of one level together, in an order that is the same in every game.
        struct Found
        {
            Index level;
            pcstr name;
            CSE_ALifeSmartZone* terrain;
        };
        xr_vector<Found> all;
        for (const auto& [id, terrain] : m_alife.smart_terrains().objects())
            all.push_back({ level_of(terrain->m_tGraphID), terrain->name_replace(), terrain });
        std::ranges::sort(all, [](const Found& a, const Found& b) {
            if (a.level != b.level)
                return a.level < b.level;
            const int order = xr_strcmp(a.name, b.name);
            return order ? order < 0 : a.terrain->ID < b.terrain->ID;
        });
        if (all.size() > life::Limits::places)
        {
            Msg("! [LIFE] %zu terrains: the life knows the first %u", all.size(), life::Limits::places);
            all.resize(life::Limits::places);
        }

        m_map.places.resize(all.size());
        for (size_t i = 0; i < all.size(); ++i)
        {
            CSE_ALifeSmartZone& terrain = *all[i].terrain;
            m_terrains.push_back(&terrain);
            life::Place& place = m_map.places[i];
            place.name = all[i].name;
            place.object = terrain.ID;
            place.level = all[i].level;
            place.vertex = place.level == none ? none : Index(terrain.m_tGraphID);
            place.x = terrain.o_Position.x;
            place.y = terrain.o_Position.y;
            place.z = terrain.o_Position.z;
            place.room = LifeEvidence::Room(terrain); // (one without ways has as much open ground)
            place.region = region_named(
                LifeEvidence::Region(terrain, place.level == none ? "" : m_map.levels[place.level].name.c_str()));
            if (place.level == none)
                continue;
            life::Level& level = m_map.levels[place.level];
            if (!level.places++)
                level.first_place = Index(i);
        }
        for (life::Level& level : m_map.levels)
            level.region = level.places ? prevailing_region(level) : region_named(level.name);

        const CPatrolPathStorage* const ways = ai().get_patrol_paths();
        for (size_t i = 0; i < m_map.places.size(); ++i)
        {
            if (ways)
                LifeSeats::Read(m_map, Index(i), *ways);
            LifeEvidence::Place(m_rules, m_map, *m_terrains[i], m_map.places[i]);
        }
    }

    Index prevailing_region(const life::Level& level) const
    {
        xr_vector<u16> counts(m_map.regions.size());
        for (u32 i = 0; i < level.places; ++i)
            ++counts[m_map.places[level.first_place + i].region];
        return Index(std::ranges::max_element(counts) - counts.begin());
    }

    // ---- whom a terrain admits --------------------------------------------------------------------------------------

    // By the rule of the terrains' own scripts: who is not named may come, and so may all where `all` says so.
    void read_marks()
    {
        const size_t communities = m_rules.communities.size();
        m_map.communities = u8(communities);
        m_map.marks.assign(m_map.places.size() * communities, 1);
        string_path path;
        if (!FS.exist(path, "$game_config$", "misc" DELIMITER "simulation_objects_props.ltx"))
            return;
        const CInifile ini(path, true, true, false);
        const auto mark = [&ini](const pcstr section, const pcstr name) {
            return ini.line_exist(section, name) ? std::clamp(std::atoi(ini.r_string(section, name)), 0, 0xff) : -1;
        };
        for (size_t i = 0; i < m_map.places.size(); ++i)
        {
            const pcstr name = m_map.places[i].name.c_str();
            const pcstr section = ini.section_exist(name) ? name : "default";
            if (!ini.section_exist(section))
                continue;
            const int all = mark(section, "all");
            for (size_t community = 0; community < communities; ++community)
            {
                const int own = mark(section, m_rules.communities[community].name.c_str());
                m_map.marks[i * communities + community] = u8(std::max(own < 0 ? 1 : own, all));
            }
            if (mark(section, "surge") > 0)
                add(Index(i), Kinds::Shelter);
            if (mark(section, "lair") > 0 ||
                std::ranges::any_of(LifeEvidence::NamesOfBeasts(m_rules),
                    [&](const shared_str& beasts) { return mark(section, beasts.c_str()) > 0; }))
                add(Index(i), Kinds::Lair);
        }
    }

    // ---- what stands there ------------------------------------------------------------------------------------------

    void look_at_objects()
    {
        for (const auto& [id, object] : m_alife.objects().objects())
        {
            const Index level = level_of(object->m_tGraphID);
            if (level == none)
                continue;
            if (auto* const person = smart_cast<CSE_ALifeHumanAbstract*>(object))
            {
                if (person->g_Alive())
                    look_at_person(*person);
            }
            else if (smart_cast<const CSE_ALifeLevelChanger*>(object))
            {
                const Index place = nearest(m_map, level, object->o_Position, g_terrains->receives);
                if (place != none && std::ranges::find(m_passages, place) == m_passages.end())
                    m_passages.push_back(place);
            }
            else if (object->m_ini_string.size() && strstr(object->m_ini_string.c_str(), "[anomal_zone]"))
                add(nearest(m_map, level, object->o_Position, g_terrains->bears), Kinds::Field);
        }
    }

    // Where somebody serves is a base, whether a job of the terrain says so or he himself.
    void look_at_person(CSE_ALifeHumanAbstract& person)
    {
        const life::fact::PersonHere here = LifeEvidence::Person(m_rules, m_map, person);
        if (!(here.evidence & life::fact::Evidence::Serves))
            return;
        Index place = m_map.place_of(person.m_smart_terrain_id);
        if (place == none)
            place = PlaceAt(m_map, person.m_tGraphID, person.o_Position);
        if (place == none || !may_add(place))
            return;
        u16& kinds = m_map.places[place].kinds;
        kinds = u16((kinds & ~u32(Kinds::Camp)) | Kinds::Base);
    }

    // People for whom data name no way in come by the passages of the levels they are born on, or by any.
    void give_sources()
    {
        life::Communities named = 0, born = 0;
        xr_vector<life::Communities> born_on(m_map.levels.size());
        for (size_t i = 0; i < m_map.places.size(); ++i)
        {
            const life::Place& place = m_map.places[i];
            named |= place.sources;
            for (const shared_str& squad : LifeEvidence::BornAt(*m_terrains[i]))
            {
                const life::Communities community =
                    life::community_bit(LifeEvidence::SquadBrings(m_rules, squad).community);
                born |= community;
                if (place.level != none)
                    born_on[place.level] |= community;
            }
        }
        life::Communities by_passages = 0;
        for (const Index place : m_passages)
            by_passages |= born_on[m_map.places[place].level];
        for (const Index i : m_passages)
        {
            life::Place& place = m_map.places[i];
            const life::Communities enter = born & ~named & (born_on[place.level] | ~by_passages);
            if (!enter || !may_add(i))
                continue;
            place.sources |= enter;
            place.kinds = u16(place.kinds | Kinds::Source);
        }
    }

    void find_outposts()
    {
        const auto important = [&](const Index i) {
            return m_map.places[i].kinds & (Kinds::Base | Kinds::Source) || std::ranges::contains(m_passages, i);
        };
        for (const life::Level& level : m_map.levels)
        {
            const u32 end = u32(level.first_place) + level.places;
            for (u32 i = level.first_place; i < end; ++i)
            {
                const life::Place& place = m_map.places[i];
                const u32 beds = place.seats_of[u32(SeatKind::Bed)];
                const u32 posts = place.seats_of[u32(SeatKind::Post)] + place.seats_of[u32(SeatKind::Lookout)];
                if (posts <= beds || place.kinds & Kinds::Base)
                    continue;
                const Fvector position{ place.x, place.y, place.z };
                for (u32 other = level.first_place; other < end; ++other)
                {
                    const life::Place& near_it = m_map.places[other];
                    if (!important(Index(other)) || (other == i && !std::ranges::contains(m_passages, Index(i))) ||
                        position.distance_to_sqr(Fvector{ near_it.x, near_it.y, near_it.z }) >
                            g_terrains->watches * g_terrains->watches)
                        continue;
                    add(Index(i), Kinds::Outpost);
                    break;
                }
            }
        }
    }

    // A level whose weather has no sun at any hour lies under the ground.
    static bool has_no_sky(const life::Level& level)
    {
        const pcstr name = level.name.c_str();
        if (!pGameIni->section_exist(name) || !pGameIni->line_exist(name, "weathers"))
            return false;
        string_path file, path;
        xr_sprintf(file, "%s.ltx", pGameIni->r_string(name, "weathers"));
        if (!FS.exist(path, "$game_weathers$", file))
            return false;
        const CInifile cycle(path, true, true, false);
        bool has_hours = false;
        for (const CInifile::Sect* const section : cycle.sections())
        {
            const pcstr hour_of_day = section->Name.c_str();
            if (!cycle.line_exist(hour_of_day, "sun_color"))
                continue;
            has_hours = true;
            if (cycle.r_fvector3(hour_of_day, "sun_color").magnitude() > EPS_L)
                return false;
        }
        return has_hours;
    }

    void find_undergrounds()
    {
        for (const life::Level& level : m_map.levels)
            if (level.places && has_no_sky(level))
                for (u32 i = 0; i < level.places; ++i)
                    add(Index(level.first_place + i), Kinds::Underground);
    }

    // ---- the levels -------------------------------------------------------------------------------------------------

    // What a level asks of whoever goes there is what those have who are born on it; one where nobody is born asks as
    // much as the hardest of its neighbours.
    void weigh_levels()
    {
        xr_vector<bool> weighed(m_map.levels.size());
        for (size_t i = 0; i < m_map.levels.size(); ++i)
        {
            life::Level& level = m_map.levels[i];
            u32 sum = 0, count = 0;
            for (u32 place = 0; place < level.places; ++place)
                for (const shared_str& squad : LifeEvidence::BornAt(*m_terrains[level.first_place + place]))
                    if (const u8 hardness = LifeEvidence::Hardness(m_rules, squad); hardness != life::none8)
                    {
                        sum += hardness;
                        ++count;
                    }
            if (count)
            {
                level.hardness = u8((sum + count / 2) / count);
                weighed[i] = true;
            }
        }
        for (bool changed = true; changed;)
        {
            changed = false;
            const xr_vector<bool> before = weighed;
            for (size_t i = 0; i < m_map.vertices.size(); ++i)
            {
                const Index from = m_map.vertices[i].level;
                if (from == none || !before[from])
                    continue;
                for (const life::Edge& edge : m_map.ways(Index(i)))
                {
                    const Index to = m_map.vertices[edge.to].level;
                    if (to == none || before[to])
                        continue;
                    m_map.levels[to].hardness = std::max(m_map.levels[to].hardness, m_map.levels[from].hardness);
                    weighed[to] = true;
                    changed = true;
                }
            }
        }
    }

    // Metres from one level to every other; ~0 where there is no way.
    xr_vector<u32> ways_from(const Index level) const
    {
        xr_vector<u32> walked(m_map.vertices.size(), ~0u), to_level(m_map.levels.size(), ~0u);
        xr_vector<std::pair<u32, Index>> open;
        const auto later = [](const auto& a, const auto& b) { return a > b; };
        for (size_t i = 0; i < m_map.vertices.size(); ++i)
            if (m_map.vertices[i].level == level)
            {
                walked[i] = 0;
                open.emplace_back(0, Index(i));
            }
        while (!open.empty())
        {
            std::ranges::pop_heap(open, later);
            const auto [metres_here, at] = open.back();
            open.pop_back();
            if (metres_here != walked[at])
                continue;
            if (const Index here = m_map.vertices[at].level; here != none)
                to_level[here] = std::min(to_level[here], metres_here);
            for (const life::Edge& edge : m_map.ways(at))
            {
                const u32 there = metres_here + edge.length;
                if (there >= walked[edge.to])
                    continue;
                walked[edge.to] = there;
                open.emplace_back(there, edge.to);
                std::ranges::push_heap(open, later);
            }
        }
        return to_level;
    }

    // The centre is, among the hardest levels, the one that lies the farthest from where the inexperienced are.
    void measure_from_centre()
    {
        const size_t count = m_map.levels.size();
        if (!count)
            return;
        xr_vector<xr_vector<u32>> ways(count);
        m_team.each(count, [&](const size_t i) { ways[i] = ways_from(Index(i)); });

        const u32 hardest = std::ranges::max_element(m_map.levels, {}, &life::Level::hardness)->hardness;
        size_t centre = 0;
        u64 farthest = 0;
        for (size_t i = 0; i < count; ++i)
        {
            if (m_map.levels[i].hardness + g_terrains->as_hard < hardest)
                continue;
            u64 sum = 0;
            for (size_t from = 0; from < count; ++from)
                if (ways[i][from] != ~0u)
                    sum += u64(ways[i][from]) * (100 - std::min<u32>(m_map.levels[from].hardness, 100));
            if (sum > farthest)
            {
                farthest = sum;
                centre = i;
            }
        }
        u32 outermost = 1;
        for (const u32 way : ways[centre])
            if (way != ~0u)
                outermost = std::max(outermost, way);
        for (size_t i = 0; i < count; ++i)
        {
            const u32 way = std::min(ways[centre][i], outermost); // (a level with no way there lies outside)
            m_map.levels[i].from_centre = u16(u64(way) * life::whole / outermost);
        }
    }
};
} // namespace

void Workers::go(const size_t count, const void* const context, Run* const run)
{
    TaskScheduler->ForEachIndex("life.minds", count, [&](const size_t index) { run(context, index); });
}

Index PlaceAt(const life::Map& map, const Index vertex, const Fvector& position)
{
    return vertex < map.vertices.size() ?
        nearest(map, map.vertices[vertex].level, position, g_terrains->stands_at) :
        none;
}

std::shared_ptr<const life::Map> Build(const life::Rules& rules) { return Builder(rules).run(); }
} // namespace LifeMap
