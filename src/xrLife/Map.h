// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground the life goes on: levels, the graph of the ways, places and the seats in them. Made once when a world
// comes up (src/xrGame/alife/life_map.h) and never changed; whatever changes about a place is PlaceState (State.h).
#pragma once

#include "Ids.h"
#include "Team.h"

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

namespace life
{
struct Level
{
    xr_string name;
    u8 id = 0;       // the game graph's
    u8 hardness = 0; // of a hundred: how experienced the people are who are born here
    Index region = none;
    u16 from_centre = 0; // thousandths of the way from the centre of the Zone to its farthest level
    Index first_place = 0, places = 0;
};

struct Vertex
{
    u32 first_edge = 0;
    u16 edges = 0;
    Index level = none; // of Map::levels
    float x = 0, y = 0, z = 0;
    u32 node = 0; // of the level's own ground
};

// Of points of the graph and of places alike.
template <class One, class Other>
[[nodiscard]] float squared_metres(const One& one, const Other& other)
{
    const float x = one.x - other.x, y = one.y - other.y, z = one.z - other.z;
    return x * x + y * y + z * z;
}

struct Edge
{
    Index to = none;
    u16 length = 0; // metres; the step from level to level has some of its own
};

namespace Kinds // of a place; one may be several
{
enum : u16
{
    Base = 1 << 0,    // somebody serves here
    Camp = 1 << 1,    // fires and beds for people
    Outpost = 1 << 2, // posts, few beds
    Shelter = 1 << 3, // from an emission
    Field = 1 << 4,   // artefacts within reach
    Lair = 1 << 5,    // beasts are admitted
    Source = 1 << 6,  // people enter and leave the Zone here
    Neutral = 1 << 7, // nobody attacks anybody here
    Underground = 1 << 8,
};
}

enum class SeatKind : u8
{
    Bed,
    Fire,
    Post,
    Walk,
    Lookout, // of a sniper
    Counter, // of a service
    Bench,   // a motion of its own at one spot
    Shelter,
    Field, // of a collector
    Ground,
    Count
};

struct Seat
{
    Index place = none;
    SeatKind kind = SeatKind::Ground;
    u8 group = 0; // seats of one fire, of one way have the same
    bool outer = false; // a post at the edge
    float x = 0, y = 0, z = 0;
    u32 node = 0;
    u32 name = 0; // CRC-32 of the way it was read from: what the job of the scripts is found by
};

struct Place
{
    xr_string name;
    u16 object = 0xffff; // of the server
    Index vertex = none, level = none, region = none;
    u16 kinds = 0;
    u8 room = 0;              // companies it admits (max_population)
    bool can_fall = true;     // may be a stake of a war
    bool told = false;        // a story, a task or a script names it
    Communities sources = 0;  // whose people enter here
    float x = 0, y = 0, z = 0;
    u32 first_seat = 0;
    u16 seats = 0;
    u16 seats_of[u32(SeatKind::Count)]{}; // how many of a kind; they lie in the order of the kinds
};

struct Region
{
    xr_string name;
};

struct Map
{
    xr_vector<Level> levels;
    xr_vector<Vertex> vertices;
    xr_vector<Edge> edges;
    xr_vector<Place> places; // those of one level lie together
    xr_vector<Seat> seats;
    xr_vector<Region> regions;
    u8 communities = 0;
    xr_vector<u8> marks;     // [place * communities + community]: how gladly it goes there, 0 not at all
    xr_vector<u16> far;      // [from * places + to]: the way between two places in tens of metres; 0xffff none

    [[nodiscard]] u8 mark(const Index place, const u8 community) const
    {
        return community < communities ? marks[size_t(place) * communities + community] : 0;
    }
    // Metres; ~0 when there is no way.
    [[nodiscard]] u32 metres(const Index from, const Index to) const
    {
        const u16 tens = far[size_t(from) * places.size() + to];
        return tens == 0xffff ? ~0u : u32(tens) * 10;
    }
    [[nodiscard]] std::span<const Edge> ways(const Index vertex) const
    {
        const Vertex& v = vertices[vertex];
        return {edges.data() + v.first_edge, v.edges};
    }
    [[nodiscard]] std::span<const Seat> seats_at(const Index place) const
    {
        const Place& p = places[place];
        return {seats.data() + p.first_seat, p.seats};
    }
    // By the number of the server's object; none when there is no such place
    [[nodiscard]] Index place_of(u16 object) const;
    [[nodiscard]] Index place_named(pcstr name) const;
    [[nodiscard]] Index level_named(pcstr name) const;

    // Fills `far` and the finders of names and numbers; called once, when all else is there.
    void finish(Team& team);

private:
    xr_vector<std::pair<u16, Index>> m_objects;
    xr_vector<std::pair<xr_string, Index>> m_names;
};
} // namespace life
