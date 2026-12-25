// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The world of a save made here: its chunks as the game writes them, filled with objects that are none of a game's. (Apart
// from the files of a save, whose makers check what they do: the fuzzers link no part of the tests.)
#pragma once

#include "check.h"

#include "xrGame/base/alife_space.h"

#include <format>
#include <string>
#include <vector>

namespace tests
{
struct MadeWorld
{
    xr_vector<u8> bytes;
    u64 time{};
    std::string spawn;
    std::vector<u8> actor; // his record: two sizes and the bytes behind each
};

// `places` is how many points of a spawn file the world remembers: they lie before the objects.
inline MadeWorld make_world(Random& random, const u32 objects, const u32 places)
{
    MadeWorld made;
    made.time = u64(random.next()) << 8;
    made.spawn = std::format("spawn_{}", random.below(100));

    CMemoryWriter world;
    world.open_chunk(ALIFE_CHUNK_DATA);
    world.w_u32(ALIFE_VERSION);
    world.close_chunk();

    world.open_chunk(GAME_TIME_CHUNK_DATA);
    world.w_u64(made.time);
    world.w_float(10.f);
    world.w_float(10.f);
    world.close_chunk();

    world.open_chunk(SPAWN_CHUNK_DATA);
    world.open_chunk(0);
    world.w_stringZ(made.spawn.c_str());
    const u32 guid[4]{random.next(), random.next(), random.next(), random.next()};
    world.w(guid, sizeof(guid));
    world.close_chunk();
    world.open_chunk(1);
    for (u32 i = 0; i < places; ++i)
    {
        world.w_u32(i);
        world.w_u32(0);
    }
    world.close_chunk();
    world.close_chunk();

    world.open_chunk(OBJECT_CHUNK_DATA);
    world.w_u32(objects);
    for (u32 i = 0; i < objects; ++i)
    {
        const size_t begin = world.tell();
        for (u32 packet = 0; packet < 2; ++packet)
        {
            // Names that many objects share, places and states that differ: about as well packed as a game's.
            std::string record = std::format("section_{}", random.below(40)) + '\0' + std::format("object_{}_{}", i, packet) + '\0';
            for (u32 values = random.below(i ? 40 : 200); values; --values)
            {
                const u32 value = random.below(3) ? random.below(4) : random.next();
                record.append(reinterpret_cast<const char*>(&value), sizeof(value));
            }
            world.w_u16(u16(record.size()));
            world.w(record.data(), record.size());
        }
        if (!i)
            made.actor.assign(world.pointer() + begin, world.pointer() + world.tell());
    }
    world.close_chunk();

    world.open_chunk(REGISTRY_CHUNK_DATA);
    for (u32 i = 0; i < objects; ++i)
        world.w_u32(random.below(objects));
    world.close_chunk();

    made.bytes.assign(world.pointer(), world.pointer() + world.tell());
    return made;
}
} // namespace tests
