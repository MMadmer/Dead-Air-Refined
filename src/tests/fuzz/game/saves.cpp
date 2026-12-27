// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a player brings from another computer: a save and what lies beside it.
#include "../fuzz.h"

#include "xrGame/StdAfx.h"

#include "xrGame/alife/save_components.h"
#include "xrGame/base/save_extension_chunk_ids.h"
#include "xrGame/base/save_extension_container.h"
#include "xrGame/alife/saved_world.h"
#include "xrGame/level/ground_water_game.h"

#include "../../made_world.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

FUZZ(save_extension)
{
    SaveExtensionContainer::Container container;
    if (SaveExtensionContainer::load_detached(bytes, container) != SaveExtensionContainer::LoadResult::Valid)
        return;
    xr_vector<u8> written;
    if (!SaveExtensionContainer::build(container.binding, container.chunks, written))
        std::abort();
}
SEEDS(save_extension)
{
    SaveExtensionContainer::ChunkList chunks(2);
    chunks[0].type = SaveExtensionChunkIds::HelmetFilters;
    chunks[0].version = 1;
    chunks[0].payload.assign(40, 7);
    chunks[1].type = 0x41414141;
    chunks[1].version = 2;
    chunks[1].payload.assign(300, 1);
    xr_vector<u8> file;
    if (SaveExtensionContainer::build({.scop = {.present = true}}, chunks, file))
        seeds.add(fuzz::Bytes(file));
}

FUZZ(save_components)
{
    using namespace SaveComponents;
    struct Tank final : State
    {
        float fuel{};
        void save_state(Writer& record) const override { record.write(fuel); }
        void load_state(Reader& record, u16) override
        {
            const float value = record.read<float>();
            if (record.good())
                fuel = value;
        }
    };
    SaveExtensionContainer::ChunkList chunks(1);
    chunks[0].type = SaveExtensionChunkIds::ComponentFamily | Vehicle.id;
    chunks[0].version = 1;
    chunks[0].payload.assign(bytes.begin(), bytes.end());
    clear();
    stage(chunks);
    {
        Tank tank;
        attach(Vehicle, 7, "vehicle", tank);
    }
    clear();
}
SEEDS(save_components)
{
    xr_vector<u8> records;
    SaveComponents::Writer writer(records);
    writer.write<u32>(1);
    writer.write<u16>(7);
    writer.write<u32>(crc32("vehicle", 7));
    writer.write<u16>(1);
    writer.write<u32>(sizeof(float));
    writer.write(12.5f);
    seeds.add(fuzz::Bytes(records));
}

FUZZ(ground_of_a_level)
{
    env::SavedGround ground;
    if (!GroundGame::Read(bytes, ground))
        return;
    if (!ground.cells.empty() && ground.cells.size() != ground.plan.Count() * 3)
        std::abort();
    env::GroundGrid grid;
    env::GroundPlan plan;
    plan.corner = {-20.f, 10.f};
    plan.cell = 8.f;
    plan.width = plan.depth = 9;
    grid.Lay(plan);
    grid.Put(ground);
}
SEEDS(ground_of_a_level)
{
    env::SavedGround ground;
    ground.game_ms = 1000;
    ground.plan.cell = 12.f;
    ground.plan.width = 7;
    ground.plan.depth = 5;
    for (u32 i = 0; i < 105; ++i)
        ground.cells.push_back(u8(i * 2));
    xr_vector<u8> payload;
    GroundGame::Write(ground, payload);
    seeds.add(fuzz::Bytes(payload));
}

FUZZ(save)
{
    std::array<u8, 200> start;
    const size_t read = SavedWorld::unpack_start(bytes, start);
    SavedWorld::Packed world;
    if (!SavedWorld::open(bytes, world) || world.size > 1024 * 1024)
        return;
    // Of a world that can be unpacked, its start is the same bytes.
    std::vector<u8> whole(world.size);
    if (SavedWorld::unpack(world, whole.data()) && !world.protectedEnd &&
        (read != std::min(start.size(), whole.size()) || !std::equal(start.begin(), start.begin() + read, whole.begin())))
        std::abort();
}
SEEDS(save)
{
    tests::Random random{3};
    seeds.add(fuzz::Bytes(SavedWorld::pack(tests::make_world(random, 4, 2).bytes)));
    std::string world = "The world of a save: ";
    for (u32 i = 0; i < 40; ++i)
        world += "one object and another, " + std::to_string(i * i) + "; ";
    const SavedWorld::File file = SavedWorld::pack({reinterpret_cast<const u8*>(world.data()), world.size()});
    seeds.add(fuzz::Bytes(file));
}

// A world that passes is read as far as a load reads it before the first object is made: the count of its objects is true.
FUZZ(saved_world)
{
    if (!SavedWorld::spawn_of(bytes))
        return;
    IReader world(const_cast<u8*>(bytes.data()), bytes.size());
    if (!world.find_chunk(OBJECT_CHUNK_DATA))
        std::abort();
    for (u64 packets = u64{2} * world.r_u32(); packets; --packets)
        if (!world.r_view(world.r_u16()))
            std::abort();
}
SEEDS(saved_world)
{
    tests::Random random{5};
    const xr_vector<u8> world = tests::make_world(random, 4, 2).bytes;
    seeds.add(fuzz::Bytes(world));
}
