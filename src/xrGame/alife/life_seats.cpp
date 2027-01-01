// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/life_seats.h"

#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/xrServer_Objects_ALife_All.h"
#include "alife/xrServer_Objects_Alife_Smartcovers.h"
#include "base/ai_space.h"
#include "base/clsid_game.h"

#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrAICore/Navigation/PatrolPath/patrol_point.h"
#include "xrCore/Tuning.h"

namespace LifeSeats
{
namespace
{
using life::SeatKind;

struct JobWord
{
    std::string_view word;
    JobClass job;
    bool walked; // its section ends with "_walk"
};

// The longer ones before those they end with.
constexpr JobWord job_words[]{
    {"surge_animpoint", JobClass::Surge, false},
    {"campfire_point", JobClass::Campfire, false},
    {"beh_surge", JobClass::Exclusive, false},
    {"beh_trade", JobClass::Exclusive, false},
    {"beh", JobClass::Exclusive, false},
    {"heli", JobClass::Exclusive, false},
    {"animpoint", JobClass::Animpoint, false},
    {"point", JobClass::Point, false},
    {"sleep", JobClass::Sleep, false},
    {"home", JobClass::Home, false},
    {"surge", JobClass::Surge, true},
    {"collector", JobClass::Collector, true},
    {"walker", JobClass::Walker, true},
    {"patrol", JobClass::Patrol, true},
    {"guard", JobClass::Guard, true},
    {"sniper", JobClass::Sniper, true},
    {"camper", JobClass::Camper, true},
};

constexpr std::pair<std::string_view, JobClass> job_schemes[]{
    {"sleeper", JobClass::Sleep},
    {"walker", JobClass::Walker},
    {"patrol", JobClass::Patrol},
    {"camper", JobClass::Camper},
    {"animpoint", JobClass::Animpoint},
    {"smartcover", JobClass::Animpoint},
    {"campfire_point", JobClass::Campfire},
    {"cover", JobClass::Point},
    {"remark", JobClass::Point},
    {"mob_home", JobClass::Home},
    {"mob_walker", JobClass::Home},
    {"mob_camp", JobClass::Home},
    {"mob_jump", JobClass::Home},
    {"mob_remark", JobClass::Home},
};

constexpr std::string_view seat_words[]{
    "bed", "fire", "post", "walk", "lookout", "counter", "bench", "shelter", "field", "ground"};
static_assert(std::size(seat_words) == size_t(SeatKind::Count));

// What the ways do not say: the covers and the fires of the terrains stand in the simulation.
struct Spot
{
    xr_string name;
    Fvector position{};
    u32 node = 0;
};

struct Spots
{
    const life::Map* map = nullptr;
    xr_vector<Spot> all; // by name

    void collect()
    {
        all.clear();
        if (!ai().get_alife())
            return;
        for (const auto& [id, object] : ai().alife().objects().objects())
            if (object->m_tClassID == CLSID_Z_CAMPFIRE || dynamic_cast<const CSE_SmartCover*>(object))
                all.push_back({object->name_replace(), object->o_Position, object->m_tNodeID});
        std::ranges::sort(all, {}, &Spot::name);
    }

    [[nodiscard]] const Spot* find(const xr_string& name) const
    {
        const auto spot = std::ranges::lower_bound(all, name, {}, &Spot::name);
        return spot != all.end() && spot->name == name ? &*spot : nullptr;
    }
};

// One world is read at a time, its places one after another.
Spots s_spots;

xr_string numbered(const xr_string& place, const pcstr word, const u32 number, const pcstr tail)
{
    string512 name;
    xr_sprintf(name, "%s%s%u%s", place.c_str(), word, number, tail);
    return name;
}

u32 name_of_way(const xr_string& way) { return crc32(way.data(), u32(way.size())); }

const CPatrolPoint* first_point(const CPatrolPathStorage& ways, const xr_string& name)
{
    const CPatrolPath* const way = ways.path(shared_str(name.c_str()), true);
    return way && !way->vertices().empty() ? &way->vertices().begin()->second->data() : nullptr;
}

// configs\engine\life_terrains.ltx
struct SeatsTable
{
    u32 at_post, patrol, patrol_most, by_room, round_fire;
    float from_fire, from_middle, ring;
    Ivector2 edge_from;

    void Read(const Tuning::Section& in)
    {
        in(at_post, "at_post");
        in(patrol, "patrol");
        in(patrol_most, "patrol_most");
        in(by_room, "by_room", 0, 1000);
        in(round_fire, "round_fire", 1, 8);
        in(from_fire, "from_fire");
        in(from_middle, "from_middle");
        in(ring, "ring");
        in(edge_from, "edge_from", 1, 1000);
    }
};
const Tuning::Table<SeatsTable> g_seats{"engine_life_seats"};

// Directions around a spot, in fixed numbers: a map is the same on every system.
constexpr float around[8][2]{
    {1.f, 0.f}, {-0.5f, 0.8660254f}, {-0.5f, -0.8660254f}, {0.5f, 0.8660254f}, {-1.f, 0.f}, {0.5f, -0.8660254f},
    {0.f, 1.f}, {0.f, -1.f}};

class Finder
{
public:
    Finder(const life::Map& map, const life::Index index, const CPatrolPathStorage& paths)
        : m_ways(paths), m_place(map.places[index]), m_index(index)
    {
    }

    void read(xr_vector<life::Seat>& seats)
    {
        ways("_sleep_", "", SeatKind::Bed);
        ways("_guard_", "_walk", SeatKind::Post, g_seats->at_post);
        ways("_camper_", "_walk", SeatKind::Post);
        ways("_sniper_", "_walk", SeatKind::Lookout);
        ways("_walker_", "_walk", SeatKind::Walk);
        ways("_collector_", "_walk", SeatKind::Field);
        ways("_surge_", "_walk", SeatKind::Shelter);
        patrols();
        covers("_animpoint_", SeatKind::Bench);
        covers("_surge_animpoint_", SeatKind::Shelter);
        fires();
        written();
        ground();
        mark_edge();
        seats.swap(m_seats);
    }

private:
    const CPatrolPathStorage& m_ways;
    const life::Place& m_place;
    const life::Index m_index;
    xr_vector<life::Seat> m_seats;
    u8 m_group = 0;

    void add(const SeatKind kind, const xr_string& name, const Fvector& position, const u32 node)
    {
        life::Seat& seat = m_seats.emplace_back();
        seat.place = m_index;
        seat.kind = kind;
        seat.group = m_group;
        seat.x = position.x;
        seat.y = position.y;
        seat.z = position.z;
        seat.node = node;
        seat.name = name_of_way(name);
    }

    void ways(const pcstr word, const pcstr tail, const SeatKind kind, const u32 seats = 1)
    {
        for (u32 i = 1;; ++i)
        {
            const xr_string name = numbered(m_place.name, word, i, tail);
            const CPatrolPoint* const point = first_point(m_ways, name);
            if (!point)
                return;
            ++m_group;
            for (u32 n = 0; n < seats; ++n)
                add(kind, name, point->position(), point->level_vertex_id());
        }
    }

    // The first point of a patrol says for how many men it is: "wp00|a=patrol|count=2".
    void patrols()
    {
        for (u32 i = 1;; ++i)
        {
            const xr_string name = numbered(m_place.name, "_patrol_", i, "_walk");
            const CPatrolPoint* const point = first_point(m_ways, name);
            if (!point)
                return;
            const pcstr words = point->name().c_str();
            const pcstr count = words ? strstr(words, "|count=") : nullptr;
            const u32 men = count ? std::min(u32(std::max(atoi(count + 7), 0)), g_seats->patrol_most) : g_seats->patrol;
            ++m_group;
            for (u32 n = 0; n < men; ++n)
                add(SeatKind::Walk, name, point->position(), point->level_vertex_id());
        }
    }

    void covers(const pcstr word, const SeatKind kind)
    {
        for (u32 i = 1;; ++i)
        {
            const xr_string name = numbered(m_place.name, word, i, "");
            const Spot* const cover = s_spots.find(name);
            if (!cover)
                return;
            ++m_group;
            add(kind, name, cover->position, cover->node);
        }
    }

    // As many jobs as the scripts make for a fire and for the open ground (gulag_general).
    [[nodiscard]] u32 loose_jobs() const { return m_place.room ? m_place.room * g_seats->by_room : 1u; }

    void fires()
    {
        const float metres = g_seats->from_fire;
        xr_vector<const Spot*> burning;
        for (u32 i = 1;; ++i)
        {
            const Spot* const fire = s_spots.find(numbered(m_place.name, "_campfire_", i, ""));
            if (!fire)
                break;
            burning.push_back(fire);
        }
        const u32 count = std::min(loose_jobs(), u32(burning.size()) * g_seats->round_fire);
        const u8 first = m_group;
        for (u32 i = 0; i < count; ++i)
        {
            const u32 fire = i % u32(burning.size());
            const float* const side = around[i / u32(burning.size())];
            Fvector position = burning[fire]->position;
            position.x += side[0] * metres;
            position.z += side[1] * metres;
            m_group = u8(first + 1 + fire);
            add(SeatKind::Fire, numbered(m_place.name, "_campfire_point_", i + 1, ""), position,
                burning[fire]->node == ~0u ? ground_node() : burning[fire]->node);
        }
        m_group = u8(first + burning.size());
    }

    void ground()
    {
        ++m_group;
        for (u32 i = 0; i < loose_jobs(); ++i)
        {
            const float metres = g_seats->from_middle + g_seats->ring * float(i / 8);
            Fvector position{m_place.x + around[i % 8][0] * metres, m_place.y, m_place.z + around[i % 8][1] * metres};
            add(SeatKind::Ground, numbered(m_place.name, "_point_", i + 1, ""), position, ground_node());
        }
    }

    [[nodiscard]] CSE_ALifeDynamicObject* terrain() const
    {
        return ai().get_alife() ? ai().alife().objects().object(m_place.object, true) : nullptr;
    }

    [[nodiscard]] u32 ground_node() const
    {
        const CSE_ALifeDynamicObject* const object = terrain();
        return object ? object->m_tNodeID : 0;
    }

    // The counters of services, and whatever says by `life_seats` which seat it is: the written jobs of the terrain.
    void written()
    {
        CSE_ALifeDynamicObject* const object = terrain();
        if (!object)
            return;
        CInifile& own = object->spawn_ini();
        const pcstr file = value(own, "smart_terrain", "cfg");
        if (!file)
        {
            written(own);
            return;
        }
        string_path path;
        if (FS.exist(path, "$game_config$", file))
            written(CInifile(path, true, true, false));
    }

    void written(const CInifile& terrain_ini)
    {
        if (terrain_ini.section_exist("exclusive"))
        {
            for (const CInifile::Item& item : terrain_ini.r_section("exclusive").Data)
                if (item.first.size() && item.second.size())
                    written(item.first.c_str(), item.second.c_str());
            return;
        }
        for (u32 i = 1;; ++i)
        {
            string32 line;
            xr_sprintf(line, "work%u", i);
            const pcstr job = value(terrain_ini, "smart_terrain", line);
            if (!job)
                return;
            written(line, job);
        }
    }

    void written(const pcstr job, const pcstr file)
    {
        string_path path;
        if (!FS.exist(path, "$game_config$", (xr_string("scripts\\") + file).c_str()))
            return;
        const CInifile ini(path, true, true, false);
        const xr_string logic = xr_string("logic@") + job;
        SeatKind kind = SeatKind::Count;
        if (const pcstr said = value(ini, logic.c_str(), "life_seats"))
            kind = kind_named(said);
        else if (value(ini, logic.c_str(), "trade") || value(ini, logic.c_str(), "level_spot"))
            kind = SeatKind::Counter;
        const pcstr active = value(ini, logic.c_str(), "active");
        if (kind == SeatKind::Count || !active || !ini.section_exist(active))
            return;

        if (const pcstr cover = value(ini, active, "cover_name"))
        {
            if (const Spot* const spot = s_spots.find(cover))
            {
                ++m_group;
                add(kind, spot->name, spot->position, spot->node);
            }
            return;
        }
        for (const pcstr field : {"path_walk", "path_main", "path_home"})
            if (const pcstr way = value(ini, active, field))
            {
                const pcstr prefix = value(ini, logic.c_str(), "prefix_name");
                xr_string name = prefix ? prefix : m_place.name;
                name = name == "nil" ? xr_string(way) : name + "_" + way;
                if (const CPatrolPoint* const point = first_point(m_ways, name))
                {
                    ++m_group;
                    add(kind, name, point->position(), point->level_vertex_id());
                }
                return;
            }
    }

    static pcstr value(const CInifile& ini, const pcstr section, const pcstr line)
    {
        if (!ini.section_exist(section) || !ini.line_exist(section, line))
            return nullptr;
        const pcstr text = ini.r_string(section, line);
        return text && *text ? text : nullptr;
    }

    static SeatKind kind_named(const std::string_view word)
    {
        const auto found = std::ranges::find(seat_words, word);
        return SeatKind(found - std::begin(seat_words));
    }

    void mark_edge()
    {
        const auto far_from_middle = [this](const life::Seat& seat) {
            const float x = seat.x - m_place.x, z = seat.z - m_place.z;
            return x * x + z * z;
        };
        float farthest = 0;
        for (const life::Seat& seat : m_seats)
            farthest = std::max(farthest, far_from_middle(seat));
        const float part = float(g_seats->edge_from.x * g_seats->edge_from.x),
                    whole = float(g_seats->edge_from.y * g_seats->edge_from.y);
        for (life::Seat& seat : m_seats)
            seat.outer = (seat.kind == SeatKind::Post || seat.kind == SeatKind::Lookout) &&
                far_from_middle(seat) * whole >= farthest * part;
    }
};
} // namespace

JobClass ClassOf(const pcstr job_section)
{
    constexpr std::string_view logic = "logic@";
    std::string_view job(job_section ? job_section : "");
    if (!job.starts_with(logic))
    {
        const std::string_view scheme = job.substr(0, job.find('@'));
        const auto found = std::ranges::find(job_schemes, scheme, &std::pair<std::string_view, JobClass>::first);
        return found != std::end(job_schemes) ? found->second : JobClass::Exclusive;
    }

    // "logic@<terrain>_<word>_<number>[_walk]": read from its end, a terrain may have any of the words in its own name.
    job.remove_prefix(logic.size());
    constexpr std::string_view walk = "_walk";
    const bool walked = job.ends_with(walk);
    if (walked)
        job.remove_suffix(walk.size());
    const size_t last = job.find_last_not_of("0123456789");
    if (last == std::string_view::npos || last + 1 == job.size() || job[last] != '_')
        return JobClass::Exclusive;
    job = job.substr(0, last);
    for (const JobWord& known : job_words)
        if (known.walked == walked && job.size() > known.word.size() && job.ends_with(known.word) &&
            job[job.size() - known.word.size() - 1] == '_')
            return known.job;
    return JobClass::Exclusive;
}

void Read(life::Map& map, const life::Index place, const CPatrolPathStorage& ways)
{
    if (!place || s_spots.map != &map)
    {
        s_spots.map = &map;
        s_spots.collect();
    }

    xr_vector<life::Seat> found;
    Finder(map, place, ways).read(found);
    std::ranges::stable_sort(found, {}, &life::Seat::kind);
    constexpr size_t most = 0xffff;
    if (found.size() > most)
        found.resize(most);

    life::Place& of = map.places[place];
    of.first_seat = u32(map.seats.size());
    of.seats = u16(found.size());
    std::ranges::fill(of.seats_of, u16(0));
    for (const life::Seat& seat : found)
        ++of.seats_of[u32(seat.kind)];
    map.seats.insert(map.seats.end(), found.begin(), found.end());

    if (size_t(place) + 1 == map.places.size())
        s_spots = {};
}

life::SeatKind SeatOf(const JobClass job)
{
    switch (job)
    {
    case JobClass::Campfire: return SeatKind::Fire;
    case JobClass::Sleep: return SeatKind::Bed;
    case JobClass::Animpoint: return SeatKind::Bench;
    case JobClass::Sniper: return SeatKind::Lookout;
    case JobClass::Camper:
    case JobClass::Guard: return SeatKind::Post;
    case JobClass::Walker:
    case JobClass::Patrol: return SeatKind::Walk;
    case JobClass::Collector: return SeatKind::Field;
    case JobClass::Surge: return SeatKind::Shelter;
    case JobClass::Exclusive: return SeatKind::Counter;
    case JobClass::Point:
    case JobClass::Home:
    case JobClass::Count: break;
    }
    return SeatKind::Ground;
}
} // namespace LifeSeats
