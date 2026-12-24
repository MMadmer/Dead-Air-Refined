// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "server_entity_loading.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrServerEntities/object_factory.h"
#include "xrServerEntities/xrMessages.h"
#include "xrServer_Objects.h"

#include <algorithm>
#include <cstring>

namespace
{
// What one thread takes at a time.
constexpr u32 RecordsOfPart = 128;
constexpr u32 RecordPadding = 256;

std::span<const u8> next_packet(IReader& stream, pcstr name)
{
    const u32 size = stream.r_u16();
    CHECK_OR_EXIT(size < NET_PacketSizeLimit, make_string("Invalid %s packet size: %u", name, size));
    const void* bytes = stream.r_view(size);
    CHECK_OR_EXIT(bytes, make_string("The file ends within the %s packet of an object", name));
    return {static_cast<const u8*>(bytes), size};
}

// The section's name stands behind the packet's id.
std::string_view section_of(std::span<const u8> spawn)
{
    u16 id{};
    if (spawn.size() >= sizeof(id))
        std::memcpy(&id, spawn.data(), sizeof(id));
    R_ASSERT2(M_SPAWN == id, "Invalid packet ID (!= M_SPAWN)");
    spawn = spawn.subspan(sizeof(id));
    return {reinterpret_cast<pcstr>(spawn.data()), size_t(std::ranges::find(spawn, u8{}) - spawn.begin())};
}

// The bytes with zeros behind them. Answers how many the bytes are.
u32 fill_packet(NET_Packet& packet, std::span<const u8> bytes)
{
    const u32 size = u32(bytes.size());
    const u32 padding = std::min(RecordPadding, NET_PacketSizeLimit - size);
    std::ranges::copy(bytes, packet.B.data);
    std::fill_n(packet.B.data + size, padding, u8{});
    packet.B.count = size + padding;
    return size;
}
} // namespace

void ServerEntityLoading::add(IReader& spawn, IReader& update)
{
    Record& record = m_records.emplace_back();
    record.spawn = next_packet(spawn, "spawn");
    record.update = next_packet(update, "update");

    const std::string_view name = section_of(record.spawn);
    const auto [found, first] = m_kind_of.try_emplace(name, u32(m_kinds.size()));
    record.kind = found->second;
    if (!first)
        return;
    Kind& kind = m_kinds.emplace_back();
    kind.section = xr_string(name).c_str();
    kind.known = pSettings->section_exist(kind.section) && pSettings->line_exist(kind.section.c_str(), "class");
    if (kind.known)
        kind.class_id = pSettings->r_clsid(kind.section, "class");
}

CSE_Abstract* ServerEntityLoading::make(const Kind& kind)
{
    return kind.known ? object_factory().server_object(kind.class_id, kind.section.c_str(), true) : nullptr;
}

ServerEntityLoading::Fit ServerEntityLoading::read(const Record& record, NET_Packet& packet)
{
    const u32 spawn_size = fill_packet(packet, record.spawn);
    if (record.native)
        record.entity->spawn_read_native(packet);
    else
        record.entity->Spawn_Read(packet);
    const bool spawn_fits = packet.r_tell() <= spawn_size;

    const u32 update_size = fill_packet(packet, record.update);
    u16 id;
    packet.r_begin(id);
    R_ASSERT2(M_UPDATE == id, "Invalid packet ID (!= M_UPDATE)");
    record.entity->UPDATE_Read(packet);
    if (!spawn_fits)
        return Fit::Nothing;
    return packet.r_tell() <= update_size ? Fit::Whole : Fit::Spawn;
}

void ServerEntityLoading::run()
{
    CTimer timer;
    timer.Start();
    for (Record& record : m_records)
    {
        record.entity = make(m_kinds[record.kind]);
        if (!record.entity)
            continue;
        // (Whoever trades may draw his character as he is read, by chance and among those that are left.)
        record.native = record.entity->state_is_read_natively() && !record.entity->cast_trader_abstract();
        m_read_in_turn += !record.native;
    }
    m_made_ms = timer.GetElapsed_sec() * 1000.f;

    xr_parallel_for("server entities: read", TaskRange<u32>(0, count(), RecordsOfPart), [this](const TaskRange<u32>& part) {
        NET_Packet packet;
        for (u32 i = part.begin(); i != part.end(); ++i)
            if (Record& record = m_records[i]; record.native)
                record.fit = read(record, packet);
    });
    m_read_ms = timer.GetElapsed_sec() * 1000.f - m_made_ms;
}

CSE_Abstract* ServerEntityLoading::take(const u32 index)
{
    Record& record = m_records[index];
    if (record.entity && !record.native)
        record.fit = read(record, m_packet);
    return record.entity;
}

CSE_Abstract* ServerEntityLoading::make_from_spawn_data(const u32 index)
{
    const Record& record = m_records[index];
    CSE_Abstract* entity = make(m_kinds[record.kind]);
    if (entity)
    {
        fill_packet(m_packet, record.spawn);
        entity->Spawn_Read(m_packet);
    }
    return entity;
}
