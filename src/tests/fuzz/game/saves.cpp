// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a player brings from another computer: a save and what lies beside it.
#include "../fuzz.h"

#include "xrGame/StdAfx.h"

#include "save_components.h"
#include "save_extension_chunk_ids.h"
#include "save_extension_container.h"
#include "saved_world.h"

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
    if (SaveExtensionContainer::build({}, chunks, file))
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
    std::string world = "The world of a save: ";
    for (u32 i = 0; i < 40; ++i)
        world += "one object and another, " + std::to_string(i * i) + "; ";
    std::vector<u8> packed(rtc_csize(u32(world.size())));
    packed.resize(rtc_compress(packed.data(), packed.size(), world.data(), world.size()));
    CMemoryWriter file;
    for (const u32 number : SavedWorld::header(u32(world.size())))
        file.w_u32(number);
    file.w(packed.data(), packed.size());
    seeds.add(file);
}
