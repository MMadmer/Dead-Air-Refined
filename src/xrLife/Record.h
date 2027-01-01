// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The state in the three chunks of a save (docs/dead-air/SAVE_COMPATIBILITY.md). Little-endian, a count before every
// table, every row of data, community, place and level by its name; so a save lives through other data. What belongs to
// rows nobody brings now is kept asleep, Limits::sleeping records at most, and wakes with them.
#pragma once

#include "Intents.h"
#include "Facts.h"
#include "State.h"

#include <cstring>

namespace life::record
{
// 2: what a purse, a rank and a relation change by where the first had the figures themselves, what of a relation the game
// is still to be given, and fact::Gained.
constexpr u32 version = 2;

struct Bytes
{
    xr_vector<u8> zone;    // LFZ1: the clock, regions, relations, the seed, options
    xr_vector<u8> world;   // LFW1: everything else; facts not entered and intents not carried out
    xr_vector<u8> journal; // LFJ1: entries, names
    xr_vector<u8> asleep;  // inside LFW1: what no row belongs to, as it was read
};

struct Pending
{
    xr_vector<Fact> facts;
    xr_vector<Intent> intents;
};

// May run on any thread: the state is one nobody changes.
void write(const State& s, const Pending& pending, const Rules& r, const Map& m, std::span<const u8> asleep,
    Bytes& bytes);
// False when a chunk is no good: `why` says so and the state is untouched. Every index in what comes out is in its
// table.
[[nodiscard]] bool read(const Bytes& bytes, const Rules& r, const Map& m, State& s, Pending& pending,
    xr_vector<u8>& asleep, xr_string& why);

// Facts alone, for the recorder of the console (life_facts) and the test program.
void write(std::span<const Fact> facts, xr_vector<u8>& bytes);
[[nodiscard]] bool read(std::span<const u8> bytes, xr_vector<Fact>& facts);

// ---- a whole world in one file, for the test program (GrizzlyTests --as life_table) ---------------------------------
// It has no game to ask, so the file holds the ground and the relations of the data as well. It is no save: whoever
// reads it is of the same build.
struct WholeWorld
{
    xr_vector<xr_string> communities; // in the order of the game
    xr_vector<s16> relations;         // [a * communities + b]
    Map map;                          // Map::finish is still to be called
    Bytes state;
};

namespace whole_world
{
constexpr u32 mark = 0x3157464c; // LFW1, and the version after it

struct Writing
{
    xr_vector<u8>& bytes;
    void raw(void* const from, const size_t size)
    {
        const u8* const first = static_cast<const u8*>(from);
        bytes.insert(bytes.end(), first, first + size);
    }
    size_t count(const size_t size)
    {
        u32 number = u32(size);
        raw(&number, sizeof(number));
        return size;
    }
};
struct Reading
{
    std::span<const u8> bytes;
    bool good = true;
    void raw(void* const to, const size_t size)
    {
        good = good && size <= bytes.size();
        if (!good || !size)
            return;
        std::memcpy(to, bytes.data(), size);
        bytes = bytes.subspan(size);
    }
    size_t count(size_t)
    {
        u32 number = 0;
        raw(&number, sizeof(number));
        good = good && number <= bytes.size(); // (no row is less than a byte)
        return good ? number : 0;
    }
};

template <class Flow, typename... Values>
void values(Flow& flow, Values&... all)
{
    static_assert((std::is_trivially_copyable_v<Values> && ...));
    (flow.raw(&all, sizeof(all)), ...);
}
template <class Flow>
void text(Flow& flow, xr_string& all)
{
    all.resize(flow.count(all.size()));
    flow.raw(all.data(), all.size());
}
template <class Flow, typename Row, typename Function>
void rows(Flow& flow, xr_vector<Row>& all, const Function& each)
{
    all.resize(flow.count(all.size()));
    for (Row& row : all)
        each(row);
}
template <class Flow, typename Row>
void rows(Flow& flow, xr_vector<Row>& all)
{
    rows(flow, all, [&flow](Row& row) { values(flow, row); });
}

template <class Flow>
void pass(Flow& flow, WholeWorld& world)
{
    rows(flow, world.communities, [&flow](xr_string& name) { text(flow, name); });
    rows(flow, world.relations);
    Map& map = world.map;
    rows(flow, map.levels, [&flow](Level& row) {
        text(flow, row.name);
        values(flow, row.id, row.hardness, row.region, row.from_centre, row.first_place, row.places);
    });
    rows(flow, map.vertices);
    rows(flow, map.edges);
    rows(flow, map.places, [&flow](Place& row) {
        text(flow, row.name);
        values(flow, row.object, row.vertex, row.level, row.region, row.kinds, row.room, row.can_fall, row.told,
            row.sources, row.x, row.y, row.z, row.first_seat, row.seats, row.seats_of);
    });
    rows(flow, map.seats);
    rows(flow, map.regions, [&flow](Region& row) { text(flow, row.name); });
    values(flow, map.communities);
    rows(flow, map.marks);
    rows(flow, world.state.zone);
    rows(flow, world.state.world);
    rows(flow, world.state.journal);
}
} // namespace whole_world

inline void write(const State& s, const Rules& r, const Map& m, xr_vector<u8>& bytes)
{
    WholeWorld world;
    for (const Community& community : r.communities)
        world.communities.push_back(community.name);
    for (const Pair& pair : r.pairs)
        world.relations.push_back(pair.relation);
    world.map = m;
    write(s, {}, r, m, {}, world.state);
    bytes.clear();
    whole_world::Writing flow{bytes};
    u32 head[]{whole_world::mark, version};
    whole_world::values(flow, head);
    whole_world::pass(flow, world);
}
// False when the file is none of these, or of another version.
[[nodiscard]] inline bool read(const std::span<const u8> bytes, WholeWorld& world)
{
    whole_world::Reading flow{bytes};
    u32 head[2]{};
    whole_world::values(flow, head);
    if (!flow.good || head[0] != whole_world::mark || head[1] != version)
        return false;
    whole_world::pass(flow, world);
    return flow.good && flow.bytes.empty();
}
} // namespace life::record
