// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Reading.h"
#include "Systems.h"

namespace life::read
{
namespace
{
// configs\engine\life_meetings.ltx
struct Wounds
{
    u16 lame_below;

    void Read(const Tuning::Section& in)
    {
        in(lame_below, "lame_below");
    }
};
const Tuning::Table<Wounds> g_wounds{"engine_life_wounds"};

constexpr s64 milliseconds_of_day = s64(day) * 1000;

// Whoever goes with another company is where that one is.
const Company& walking(const State& s, const Company& company)
{
    if (!(company.flags & Flags::Led) || company.with >= s.companies.size())
        return company;
    const Company& ahead = s.companies[company.with];
    return ahead.way == Way::Gone ? company : ahead;
}
} // namespace

Index leader(const State& s, const Company& company) { return companies::leader(s, company); }

s32 tally(const Past& past, const Tally which)
{
    switch (which)
    {
    case Tally::People: return past.people;
    case Tally::Beasts: return past.beasts;
    case Tally::Artefacts: return past.artefacts;
    case Tally::Outings: return past.outings;
    case Tally::Wounds: return past.wounds;
    case Tally::Saved: return past.saved;
    case Tally::Places: return past.places;
    }
    return 0;
}

// ---- where somebody is ----------------------------------------------------------------------------------------------

u32 metres(const Map& m, const Index from, const Index to)
{
    if (from >= m.vertices.size())
        return 0;
    for (const Edge& edge : m.ways(from))
        if (edge.to == to)
            return edge.length;
    return 0;
}

s32 pace(const State& s, const Rules& r, const Company& company)
{
    s32 slowest = whole;
    for (Index i = company.first; i < s.people.size(); i = s.people[i].next)
        if (s.people[i].wounded(s.now))
            slowest = r.measures.roads.wounded;
    if (company.family != none8 && company.health < g_wounds->lame_below)
        slowest = r.measures.roads.wounded;
    if (company.loads)
        slowest = std::min(slowest, r.measures.roads.loaded);
    return std::max(part(r.limit.pace, slowest), 1);
}

Whereabouts where(const State& s, const Map& m, const Rules& r, const Index company, const Time at)
{
    Whereabouts w;
    if (company >= s.companies.size())
        return w;
    const Company& own = s.companies[company];
    const Company& c = walking(s, own);
    w.from = c.vertex;
    w.place = own.place;
    if (c.way != Way::Walks || c.to == none || c.to == c.vertex)
        return w;
    const s32 speed = pace(s, r, c);
    w.to = c.to;
    w.length = float(metres(m, c.vertex, c.to));
    w.pace = float(speed) / whole;
    w.walked = std::min(w.length, float(s64(since(at, c.left)) * speed) / whole);
    return w;
}

Fvector position(const Map& m, const Whereabouts& w)
{
    Fvector at;
    at.set(0.f, 0.f, 0.f);
    if (w.to == none && w.place < m.places.size())
    {
        const Place& place = m.places[w.place];
        at.set(place.x, place.y, place.z);
        return at;
    }
    if (w.from >= m.vertices.size())
        return at;
    const Vertex& from = m.vertices[w.from];
    at.set(from.x, from.y, from.z);
    if (w.to >= m.vertices.size())
        return at;
    const Vertex& to = m.vertices[w.to];
    const float share = w.length > 0 ? w.walked / w.length : 1.f;
    // Every level has coordinates of its own: between two of them he is at one end of the passage or at the other.
    if (from.level != to.level)
    {
        if (share >= 0.5f)
            at.set(to.x, to.y, to.z);
        return at;
    }
    at.set(from.x + (to.x - from.x) * share, from.y + (to.y - from.y) * share, from.z + (to.z - from.z) * share);
    return at;
}

// ---- what he is about -----------------------------------------------------------------------------------------------

Purpose purpose(const State& s, const Rules& r, const Index person)
{
    Purpose p;
    if (person >= s.people.size() || !s.people[person].alive())
        return p;
    const Person& who = s.people[person];
    if (who.company >= s.companies.size())
    {
        p.activity = who.activity;
        p.say = p.activity < r.activities.size() ? r.activities[p.activity].say : 0;
        return p;
    }
    const Company& company = walking(s, s.companies[who.company]);
    std::ranges::copy(company.reasons, p.reasons);
    if (company.outing < r.outings.size())
    {
        // (A secret one is known to the console and to the scripts, but there are no words for it.)
        const Outing& outing = r.outings[company.outing];
        p.outing = company.outing;
        p.say = outing.secret ? 0 : outing.say;
        p.place = company.goal != none ? company.goal : company.place;
        p.about = company.purpose;
    }
    else if (company.way == Way::Walks)
        p.place = company.goal;
    if (company.way != Way::Stays)
        return p;
    p.activity = who.activity;
    if (p.outing == none8 && p.activity < r.activities.size())
    {
        p.say = r.activities[p.activity].say;
        p.place = company.place;
    }
    return p;
}

u32 stories(const State& s, const Index person, const std::span<u32> told)
{
    if (person >= s.pasts.size())
        return 0;
    std::array<Memory, Limits::memories> known;
    u32 count = 0;
    for (const Memory& memory : s.pasts[person].memories)
        if (memory.entry && s.entry(memory.entry))
            known[count++] = memory;
    std::sort(known.begin(), known.begin() + count, [](const Memory& a, const Memory& b) {
        return a.weight != b.weight ? a.weight > b.weight : a.entry > b.entry;
    });
    count = std::min(count, u32(told.size()));
    for (u32 i = 0; i < count; ++i)
        told[i] = known[i].entry;
    return count;
}

s32 tie(const State& s, const Index person, const Serial other)
{
    if (person < s.pasts.size() && other != nobody)
        for (const Tie& known : s.pasts[person].ties)
            if (known.who == other)
                return known.value;
    return 0;
}

bool captive(const State& s, const Serial person)
{
    const Index i = s.person(person);
    const Index company = i == none ? none : s.people[i].company;
    return company != none && s.companies[company].flags & Flags::Captive;
}

// ---- factions -------------------------------------------------------------------------------------------------------

Faction faction(const State& s, const Map& m, const u8 community)
{
    Faction f;
    for (const Person& person : s.people)
        f.people += person.alive() && person.community == community ? 1 : 0;
    for (const Company& company : s.companies)
        f.companies += company.way != Way::Gone && company.community == community ? 1 : 0;
    for (size_t i = 0; i < s.places.size() && i < m.places.size(); ++i)
    {
        if (s.places[i].owner != community)
            continue;
        ++f.places;
        f.bases += m.places[i].kinds & Kinds::Base ? 1 : 0;
    }
    return f;
}

bool truce(const State& s, const u32 a, const u32 b, const Time at)
{
    return std::ranges::any_of(s.truces, [&](const Truce& made) {
        return made.until > at && ((made.a == a && made.b == b) || (made.a == b && made.b == a));
    });
}

// ---- the Zone -------------------------------------------------------------------------------------------------------

s64 calendar(const State& s, const Time at) { return s.origin + s64(at) * 1000 - s.clock.start; }

s32 age(const State& s, const Rules& r, const Index region)
{
    const s32 world = s32(s.clock.age(calendar(s, s.now)) * whole / milliseconds_of_day);
    if (region >= s.regions.size())
        return world;
    const RegionState& state = s.regions[region];
    const s32 bound = r.zone.mark_most * whole;
    const s32 mark = std::clamp(fallen(state.mark, since(s.now, state.marked), r.zone.mark_half), -bound, bound);
    // What people lost makes a region no worse than the Zone ever gets, and no worse at all while its clock stands.
    // What they won is counted from there too, or no deed would be felt once the Zone is as bad as it can be.
    const s32 worst = (s.clock.ceiling ? std::min(s.clock.ceiling, r.zone.ceiling_days) : r.zone.ceiling_days) * whole;
    if (mark >= 0)
        return s.clock.speed ? std::max(world, std::min(world + mark, worst)) : world;
    return std::max(std::min(world, worst) + mark, 0);
}

s32 curve(const State& s, const Rules& r, const u32 which)
{
    return which < Curves::Count ? r.zone.curves[which](age(s, r, none)) : whole;
}

s32 fear(const State& s, const Rules& r, const Index place, const Time at)
{
    if (place >= s.places.size())
        return 0;
    const PlaceState& state = s.places[place];
    return fallen(state.fear, since(at, state.feared), r.limit.fear_half);
}

s32 tension(const State& s, const Rules& r, const u8 a, const u8 b, const Time at)
{
    const size_t factions = r.communities.size();
    if (a == b || a >= factions || b >= factions)
        return 0;
    const Relation &one = s.relations[a * factions + b], &other = s.relations[b * factions + a];
    const s32 border = r.limit.hostile_below;
    const s32 least = one.value < border || other.value < border ? r.pair(a, b).enmity : 0;
    const s64 cooled = s64(std::max(-r.limit.tension_day, 0)) * since(at, one.at) / day;
    return s32(std::max<s64>(one.tension - cooled, least));
}
} // namespace life::read
