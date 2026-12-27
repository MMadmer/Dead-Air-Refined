// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "creature/da_ai_social.h"

#include "alife/alife_simulator.h"
#include "alife/alife_simulator_base.h"
#include "alife/alife_time_manager.h"
#include "base/ai_space.h"
#include "base/save_bytes.h"
#include "xrCommon/xr_hash_map.h"

#include <algorithm>

namespace DaAi::Social
{
namespace
{
constexpr u8 known_flags = was_warned | has_fought;
constexpr u8 worst_manner = 2;
constexpr size_t count_size = sizeof(u32);
constexpr size_t record_size = sizeof(u16) + sizeof(u32) + 2 * sizeof(u8) + sizeof(u32);
constexpr u32 max_records = nobody;

struct Record
{
    u32 section_crc{};
    u8 level{};
    u8 flags{};
    u64 until{}; // game time in milliseconds
};

xr_flat_hash_map<u16, Record> g_records;
// The records of a save are read before its clock: until somebody asks, `until` is what was left of each.
bool g_staged{};

u64 game_time()
{
    const CALifeSimulator* world = g_ai_space ? ai().get_alife() : nullptr;
    return world && world->initialized() ? world->time_manager().game_time() : 0;
}

u64 span_of(float hours) { return u64(double(hours) * 3600.0 * 1000.0); }

// The clock, with every record set by it.
u64 now()
{
    const u64 time = game_time();
    if (g_staged)
    {
        g_staged = false;
        for (auto& [id, record] : g_records)
            record.until += time;
    }
    return time;
}

Record* find(u16 id, u32 section_crc)
{
    const u64 time = now();
    const auto found = g_records.find(id);
    if (found == g_records.end())
        return nullptr;
    if (found->second.section_crc == section_crc && time < found->second.until)
        return &found->second;
    g_records.erase(found);
    return nullptr;
}
} // namespace

u8 manner(u16 id, u32 section_crc)
{
    const Record* record = find(id, section_crc);
    return record ? record->level : 0;
}

void remember(u16 id, u32 section_crc, u8 level, u8 flags, float hours)
{
    const u64 until = now() + span_of(hours);
    if (Record* record = find(id, section_crc))
        *record = {section_crc, std::max(record->level, level), u8(record->flags | flags), std::max(record->until, until)};
    else
        g_records.insert_or_assign(id, Record{section_crc, level, flags, until});
}

void fade(u16 id, u32 section_crc, float hours)
{
    if (Record* record = find(id, section_crc))
        record->until = std::min(record->until, now() + span_of(hours));
}

void save(xr_vector<u8>& payload)
{
    payload.clear();
    const u64 time = now();
    xr_vector<u16> ids;
    for (auto record = g_records.begin(); record != g_records.end();)
    {
        // Less than a second is nothing to keep.
        if (record->second.until < time + 1000)
        {
            record = g_records.erase(record);
            continue;
        }
        ids.push_back(record->first);
        ++record;
    }
    if (ids.empty())
        return;

    std::ranges::sort(ids);
    payload.reserve(count_size + ids.size() * record_size);
    SaveBytes::Writer out(payload);
    out.write(u32(ids.size()));
    for (const u16 id : ids)
    {
        const Record& record = g_records[id];
        out.write(id);
        out.write(record.section_crc);
        out.write(record.level);
        out.write(record.flags);
        out.write(u32(std::min<u64>((record.until - time) / 1000, u32(-1))));
    }
}

bool stage(const xr_vector<u8>& payload)
{
    if (payload.size() < count_size)
        return false;
    SaveBytes::Reader in(payload);
    const u32 count = in.read<u32>();
    if (count > max_records || payload.size() != count_size + size_t(count) * record_size)
        return false;

    struct Staged
    {
        u16 id{};
        Record record;
    };
    xr_vector<Staged> records;
    records.reserve(count);
    u32 skipped = 0;
    for (u32 index = 0; index < count; ++index)
    {
        Staged staged;
        u32 seconds = 0;
        in.read(staged.id, staged.record.section_crc, staged.record.level, staged.record.flags, seconds);
        const bool sound = staged.id != nobody && staged.record.level && staged.record.level <= worst_manner &&
            !(staged.record.flags & ~known_flags) && seconds;
        if (!sound)
        {
            ++skipped;
            continue;
        }
        staged.record.until = u64(seconds) * 1000;
        records.push_back(staged);
    }

    // Every copy of a doubled id is dropped, as in the other record chunks.
    std::ranges::sort(records, {}, &Staged::id);
    g_records.clear();
    g_staged = true;
    for (size_t index = 0; index < records.size();)
    {
        size_t next = index + 1;
        while (next < records.size() && records[next].id == records[index].id)
            ++next;
        if (next == index + 1)
            g_records.emplace(records[index].id, records[index].record);
        else
            skipped += u32(next - index);
        index = next;
    }

    if (skipped)
        Msg("! Ignored %u semantically invalid records in save-extension chunk 'AIS1'", skipped);
    return true;
}

void clear()
{
    g_records.clear();
    g_staged = false;
}

void forget(u16 id) { g_records.erase(id); }
} // namespace DaAi::Social
