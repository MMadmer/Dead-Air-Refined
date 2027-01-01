// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ways of companies over the graph (LIFE.md, 9): who is at which vertex, the best way as a company knows the roads,
// and how long it takes.

#include "stdafx.h"
#include "Systems.h"

namespace life::roads
{
namespace
{
constexpr u32 unknown = ~0u;

// configs\engine\life_world.ltx
struct Roads
{
    s32 blood, fights, tolls;

    void Read(const Tuning::Section& in)
    {
        in(blood, "blood", 0);
        in(fights, "fights", 0);
        in(tolls, "tolls", 0);
    }
};
const Tuning::Table<Roads> g_roads{"engine_life_roads"};

[[nodiscard]] const RoadMeasures& measures(const Life& life) { return life.r.measures.roads; }

// What a search needs, kept by the thread: a leap of time asks for some hundred ways in a row.
struct Ground
{
    xr_vector<u32> cost;
    xr_vector<Index> from;
    xr_vector<std::pair<u32, Index>> open;
    xr_vector<Index> way;
};

Ground& ground()
{
    thread_local Ground kept;
    return kept;
}

// Goes out from a vertex by what `price` asks for each edge (0: it is shut) until `goal` is reached or all within
// `most` is known. The earlier way of two equal ones stays, and of equal vertices the lower is first: chance has no
// part in it.
template <typename Price>
void spread(const Map& m, Ground& g, const Index start, const Index goal, const u32 most, const Price& price)
{
    const auto later = [](const auto& a, const auto& b) { return a > b; };
    g.cost.assign(m.vertices.size(), unknown);
    g.from.assign(m.vertices.size(), none);
    g.open.clear();
    g.cost[start] = 0;
    g.open.emplace_back(0, start);
    while (!g.open.empty())
    {
        std::ranges::pop_heap(g.open, later);
        const auto [paid, at] = g.open.back();
        g.open.pop_back();
        if (paid != g.cost[at])
            continue;
        if (at == goal)
            return;
        for (const Edge& edge : m.ways(at))
        {
            if (edge.to >= m.vertices.size())
                continue;
            const u32 asked = price(edge);
            if (!asked || asked > most - paid)
                continue;
            const u32 there = paid + asked;
            if (there >= g.cost[edge.to])
                continue;
            g.cost[edge.to] = there;
            g.from[edge.to] = at;
            g.open.emplace_back(there, edge.to);
            std::ranges::push_heap(g.open, later);
        }
    }
}

// How much a word about a road frightens, thousandths of its weight.
s32 menace(const EntryKind kind)
{
    switch (kind)
    {
    case EntryKind::Killed:
    case EntryKind::Lost:
    case EntryKind::Robbed:
    case EntryKind::CaravanLost: return g_roads->blood;
    case EntryKind::Fought:
    case EntryKind::Fled:
    case EntryKind::Wounded:
    case EntryKind::FoundDead: return g_roads->fights;
    case EntryKind::PaidToll: return g_roads->tolls;
    default: return 0;
    }
}

struct Rumour
{
    Index vertex = none, level = none, place = none;
    s32 danger = 0; // thousandths, what is left of it by now
};

struct Rumours
{
    std::array<Rumour, std::size(Known{}.entries)> all{};
    u32 count = 0;
};

Rumours heard(const Life& life, const Known& known)
{
    Rumours rumours;
    for (const u32 number : known.entries)
    {
        const Entry* entry = number ? life.s.entry(number) : nullptr;
        if (!entry)
            continue;
        const s32 weight = part(s32(entry->weight) * 10, menace(entry->kind));
        const s32 left = fallen(weight, since(life.s.now, entry->time), life.r.limit.road_half);
        if (left <= 0)
            continue;
        Rumour& rumour = rumours.all[rumours.count++];
        rumour.place = entry->place;
        rumour.vertex = entry->vertex;
        if (rumour.vertex >= life.m.vertices.size())
            rumour.vertex = entry->place < life.m.places.size() ? life.m.places[entry->place].vertex : none;
        rumour.level = rumour.vertex < life.m.vertices.size() ? life.m.vertices[rumour.vertex].level : none;
        rumour.danger = left;
    }
    return rumours;
}
} // namespace

// ---- who is where ---------------------------------------------------------------------------------------------------

// The lists lie in the order of the table, as World makes them anew after a load: the same life goes on from a save.
void leave(Life& life, const Index company)
{
    State& s = life.s;
    Company& c = s.companies[company];
    if (c.vertex < s.first_at.size())
    {
        Index* link = &s.first_at[c.vertex];
        while (*link < s.companies.size() && *link != company)
            link = &s.companies[*link].beside;
        if (*link == company)
            *link = c.beside;
    }
    c.beside = none;
    c.vertex = none;
}

void enter(Life& life, const Index company, const Index vertex)
{
    leave(life, company);
    State& s = life.s;
    if (vertex >= s.first_at.size())
        return;
    Index* link = &s.first_at[vertex];
    while (*link < company)
        link = &s.companies[*link].beside;
    Company& c = s.companies[company];
    c.beside = *link;
    c.vertex = vertex;
    *link = company;
}

// ---- the best way ---------------------------------------------------------------------------------------------------

u32 search(const Life& life, const Index company, const Index from, const Index goal, Route& found)
{
    const Map& m = life.m;
    found = {};
    if (from >= m.vertices.size() || goal >= m.vertices.size())
        return unknown;
    if (from == goal)
        return 0;

    const Company& c = life.s.companies[company];
    const Rumours rumours = heard(life, life.s.known[company]);
    const bool pack = c.family != none8, driven = c.hazard != none8;
    // A pack that lives on a level does not leave it on the way to another place there.
    const Index kept_to = pack && m.vertices[from].level == m.vertices[goal].level ? m.vertices[from].level : none;
    const u8 bears = life.r.steps[std::min<u32>(c.step, Limits::steps - 1)].led;
    const s64 afraid = measures(life).fear_of_danger, far_off = measures(life).on_the_level;
    const auto price = [&](const Edge& edge) -> u32 {
        const Index level = m.vertices[edge.to].level;
        if (kept_to != none && level != kept_to)
            return 0;
        s64 risk = 0;
        for (u32 i = 0; i < rumours.count; ++i)
        {
            const Rumour& rumour = rumours.all[i];
            risk += rumour.vertex == edge.to ? rumour.danger : rumour.level == level ? rumour.danger / far_off : 0;
        }
        // Beasts go round the walls people stand on, unless the Zone itself drives them.
        if (pack && !driven && !risk && places::in_sight_of_a_base(life, m.vertices[edge.to]))
            risk = whole;
        // Whoever has to cross a level too hard for him crosses as little of it as he can.
        if (!pack && level < m.levels.size() && m.levels[level].hardness > bears)
            risk = whole;
        return u32(std::max<s64>(edge.length, 1) * (whole + afraid * std::min<s64>(risk, whole)) / whole);
    };

    Ground& g = ground();
    spread(m, g, from, goal, unknown - 1, price);
    if (g.cost[goal] == unknown)
        return unknown;
    g.way.clear();
    for (Index at = goal; at != from; at = g.from[at])
        g.way.push_back(at);
    found.count = u8(std::min<size_t>(g.way.size(), Route::most));
    std::copy_n(g.way.rbegin(), found.count, found.points);
    return g.cost[goal];
}

bool route(const Life& life, const Index company, const Index goal_vertex, Route& found)
{
    return search(life, company, life.s.companies[company].vertex, goal_vertex, found) != unknown;
}

std::span<const u32> around(const Map& m, const Index from, const u32 most)
{
    Ground& g = ground();
    if (from >= m.vertices.size())
        g.cost.assign(m.vertices.size(), unknown);
    else
        spread(m, g, from, none, std::min(most, unknown - 1),
            [](const Edge& edge) { return std::max<u32>(edge.length, 1); });
    return {g.cost.data(), g.cost.size()};
}

// ---- how long it takes ----------------------------------------------------------------------------------------------

// The numbers are those of Reading.h: whoever draws the company sees it at the next point when it is there.
s32 pace(const Life& life, const Company& company)
{
    const State& s = life.s;
    const bool led = company.flags & Flags::Led && company.with < s.companies.size();
    return read::pace(s, life.r, led ? s.companies[company.with] : company);
}

Time travel(const Life& life, const Company& company, const u32 metres)
{
    return read::travel(metres, pace(life, company));
}

s32 danger(const Life& life, const Known& known, const Index level, const Index place)
{
    const Rumours rumours = heard(life, known);
    const Index vertex = place < life.m.places.size() ? life.m.places[place].vertex : none;
    s64 sum = 0;
    for (u32 i = 0; i < rumours.count; ++i)
    {
        const Rumour& rumour = rumours.all[i];
        if (place != none && (rumour.place == place || (vertex != none && rumour.vertex == vertex)))
            sum += rumour.danger;
        else if (level != none && rumour.level == level)
            sum += rumour.danger / s32(measures(life).on_the_level);
    }
    return s32(std::min<s64>(sum, whole));
}
} // namespace life::roads
