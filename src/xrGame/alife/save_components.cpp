// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/save_components.h"
#include "base/save_extension_chunk_ids.h"

#include "alife/alife_object_registry.h"
#include "base/save_bytes.h"

namespace SaveComponents
{
namespace
{
constexpr u16 recordsVersion = 1;

struct Record
{
    u32 section{};
    u16 version{};
    xr_vector<u8> bytes;
};

// By the component and the object: the order of the records in a chunk.
xr_map<u32, Record> records;
xr_map<u32, State*> spawned;

constexpr u32 key_of(const Component& component, u16 object) { return u32(component.id) << 16 | object; }

consteval bool components_have_ids_of_their_own()
{
    for (size_t left = 0; left < registered.size(); ++left)
    {
        if (!registered[left].id)
            return false;
        for (size_t right = left + 1; right < registered.size(); ++right)
        {
            if (registered[left].id == registered[right].id)
                return false;
        }
    }
    return true;
}
static_assert(components_have_ids_of_their_own());

void refresh(u32 key, const State& state)
{
    Record& record = records.at(key);
    record.bytes.clear();
    Writer writer(record.bytes);
    state.save_state(writer);
}

// The records of a chunk, or none when its bytes are no whole list of them.
bool decode(const Component& component, std::span<const u8> payload, xr_map<u32, Record>& result)
{
    Reader reader(payload);
    const u32 count = reader.read<u32>();
    for (u32 index = 0; index < count && reader.good(); ++index)
    {
        const u16 object = reader.read<u16>();
        Record record;
        record.section = reader.read<u32>();
        record.version = reader.read<u16>();
        const std::span<const u8> bytes = reader.bytes(reader.read<u32>());
        record.bytes.assign(bytes.begin(), bytes.end());
        if (object == u16(-1) || !result.emplace(key_of(component, object), std::move(record)).second)
            return false;
    }
    return reader.good() && reader.finished();
}
} // namespace

State::~State()
{
    if (const auto found = spawned.find(m_key); found != spawned.end() && found->second == this)
        spawned.erase(found);
}

void attach(const Component& component, u16 object, pcstr section, State& state)
{
    const u32 key = key_of(component, object);
    const u32 checksum = crc32(section, static_cast<u32>(xr_strlen(section)));
    Record& record = records[key];
    if (record.section == checksum && record.version)
    {
        // (A later game's record stays as it is for that game.)
        if (record.version > component.version)
            return;
        Reader reader(record.bytes);
        state.load_state(reader, record.version);
        if (!reader.good())
            Msg("! The saved state %u of [%s] (%u) is damaged and was left out", component.id, section, object);
    }
    record.section = checksum;
    record.version = component.version;
    state.m_key = key;
    spawned.insert_or_assign(key, &state);
}

void detach(State& state)
{
    const auto found = spawned.find(state.m_key);
    if (found == spawned.end() || found->second != &state)
        return;
    refresh(found->first, state);
    if (records.at(found->first).bytes.empty())
        records.erase(found->first);
    spawned.erase(found);
    state.m_key = 0;
}

void capture(const CALifeObjectRegistry& world, SaveExtensionGameplay::ChunkMutationList& mutations)
{
    for (const auto& [key, state] : spawned)
        refresh(key, *state);

    for (const Component& component : registered)
    {
        xr_vector<u8> payload;
        Writer writer(payload);
        u32 count = 0;
        writer.write(count);
        const auto end = records.upper_bound(key_of(component, u16(-1)));
        for (auto record = records.lower_bound(key_of(component, 0)); record != end; ++record)
        {
            const u16 object = u16(record->first);
            const bool nothing = record->second.bytes.empty() && spawned.contains(record->first);
            if (nothing || !world.object(object, true))
                continue;
            writer.write(object);
            writer.write(record->second.section);
            writer.write(record->second.version);
            writer.write(static_cast<u32>(record->second.bytes.size()));
            writer.write(record->second.bytes);
            ++count;
        }
        writer.write_at(0, count);
        mutations.push_back({{SaveExtensionChunkIds::ComponentFamily | component.id, recordsVersion, 0, std::move(payload)},
            recordsVersion, !count});
    }
}

void stage(const SaveExtensionContainer::ChunkList& chunks)
{
    for (const Component& component : registered)
    {
        const SaveExtensionContainer::Chunk* chunk =
            SaveExtensionContainer::find_chunk(chunks, SaveExtensionChunkIds::ComponentFamily | component.id);
        if (!chunk || chunk->version != recordsVersion || chunk->flags)
            continue;
        xr_map<u32, Record> loaded;
        if (decode(component, chunk->payload, loaded))
            records.merge(loaded);
        else
            Msg("! Ignored a damaged save-extension chunk of component %u", component.id);
    }
}

void forget(u16 object)
{
    for (const Component& component : registered)
    {
        const u32 key = key_of(component, object);
        spawned.erase(key);
        records.erase(key);
    }
}

void clear()
{
    spawned.clear();
    records.clear();
}
} // namespace SaveComponents
