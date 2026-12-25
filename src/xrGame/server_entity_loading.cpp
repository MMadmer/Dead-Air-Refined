// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "server_entity_loading.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrServerEntities/object_factory.h"
#include "xrServerEntities/xrMessages.h"

#include <algorithm>
#include <cstring>
#include "xrServerEntities/xrServer_Object_Base.h"

namespace
{
// What one thread takes at a time.
constexpr u32 RecordsOfPart = 128;

// Where the packets end nothing tells what is damaged in between: that ends the reading of the file.
std::span<const u8> next_packet(IReader& stream, pcstr name)
{
    const u32 size = stream.r_u16();
    CHECK_OR_EXIT(size < NET_PacketSizeLimit, make_string("Invalid %s packet size: %u", name, size));
    const void* bytes = stream.r_view(size);
    CHECK_OR_EXIT(bytes, make_string("The file ends within the %s packet of an object", name));
    return {static_cast<const u8*>(bytes), size};
}

bool is_packet_of(std::span<const u8> bytes, const u16 type)
{
    u16 id;
    if (bytes.size() < sizeof(id))
        return false;
    std::memcpy(&id, bytes.data(), sizeof(id));
    return id == type;
}

// The section's name stands behind the packet's id. Empty for what is no spawn packet.
std::string_view section_of(std::span<const u8> spawn)
{
    if (!is_packet_of(spawn, M_SPAWN))
    {
        Msg("! A record of an object is damaged: its spawn data does not begin with the mark of one");
        return {};
    }
    spawn = spawn.subspan(sizeof(u16));
    return {reinterpret_cast<pcstr>(spawn.data()), size_t(std::ranges::find(spawn, u8{}) - spawn.begin())};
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
    // The points of the game's own spawn file end before the fields that came after they were written: zeros, as ever.
    packet.construct(record.spawn.data(), u32(record.spawn.size()), false);
    if (record.native)
        record.entity->spawn_read_native(packet);
    else
        record.entity->Spawn_Read(packet);
    const bool spawn_fits = packet.r_good();

    bool update_fits = is_packet_of(record.update, M_UPDATE);
    if (update_fits)
    {
        packet.construct(record.update.data(), u32(record.update.size()), false);
        u16 id;
        packet.r_begin(id);
        record.entity->UPDATE_Read(packet);
        update_fits = packet.r_good();
    }
    return !spawn_fits ? Fit::Nothing : update_fits ? Fit::Whole : Fit::Spawn;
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

    xr_parallel_for("server entities", TaskRange<u32>(0, count(), RecordsOfPart), [this](const TaskRange<u32>& part) {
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
        m_packet.construct(record.spawn.data(), u32(record.spawn.size()), false);
        entity->Spawn_Read(m_packet);
    }
    return entity;
}
