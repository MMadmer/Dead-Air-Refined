// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a player brings from another computer: a save and what lies beside it.
#include "../fuzz.h"

#include "xrGame/StdAfx.h"

#include "saved_game_wrapper.h"
#include "save_components.h"
#include "save_extension_chunk_ids.h"
#include "save_extension_container.h"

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
    fuzz::Stream file(bytes);
    if (!CSavedGameWrapper::valid_saved_game(file))
        return;
    file.rewind();
    CSavedGameWrapper::SaveMetadata metadata;
    CSavedGameWrapper::read_metadata(file, metadata);
}
SEEDS(save)
{
    CMemoryWriter file;
    file.w_u32(u32(-1));
    file.w_u32(6);
    file.w_u32(0);
    file.w_u32(0);
    seeds.add(file);
}
