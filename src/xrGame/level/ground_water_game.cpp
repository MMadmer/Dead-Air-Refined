// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "level/ground_water_game.h"

#include "base/save_bytes.h"
#include "base/save_extension_chunk_ids.h"

#include "xrCore/Compression/rt_compressor.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Level.h"

#include <algorithm>

namespace
{
constexpr u16 kGroundVersion = 1;

// What a save keeps of one level's ground.
struct SavedGroundOf
{
    u16 number;
    xr_vector<u8> ground; // the save's, until the level takes it
};
xr_map<shared_str, SavedGroundOf> s_grounds;
xr_vector<u16> s_ground_numbers; // the numbers of the save's chunks, those this game does not read among them
} // namespace

namespace GroundGame
{
void OnLevelLoaded()
{
    std::optional<env::SavedGround> ground;
    if (const auto it = s_grounds.find(g_pGameLevel->name()); it != s_grounds.end() && !it->second.ground.empty())
    {
        ground.emplace();
        if (Read(it->second.ground, *ground))
            env::services().wind.SetDeck(ground->drift);
        else
        {
            Msg("! Save-extension chunk 'WG' %u is damaged: the ground of [%s] begins as the weather implies", it->second.number,
                it->first.c_str());
            ground.reset();
        }
    }
    env::services().ground.Restore(std::move(ground));
    // The save's own chunks hold the ground of every other level.
    for (auto& [name, level] : s_grounds)
        level.ground = {};
}

void ClearSaved()
{
    s_grounds.clear();
    s_ground_numbers.clear();
}

void StageSaved(const SaveExtensionContainer::ChunkList& chunks)
{
    for (const SaveExtensionContainer::Chunk& chunk : chunks)
    {
        if ((chunk.type & 0xFFFF0000) != SaveExtensionChunkIds::GroundWetFamily)
            continue;
        const u16 number = u16(chunk.type & 0xFFFF);
        s_ground_numbers.push_back(number);
        if (chunk.version != kGroundVersion || chunk.flags)
            continue;
        const auto end = std::find(chunk.payload.begin(), chunk.payload.end(), u8(0));
        if (end == chunk.payload.end() || end == chunk.payload.begin())
        {
            Msg("! Save-extension chunk 'WG' %u has no level's name and is left as it is", number);
            continue;
        }
        SavedGroundOf& level = s_grounds[reinterpret_cast<pcstr>(chunk.payload.data())];
        level.number = number;
        level.ground.assign(end + 1, chunk.payload.end());
    }
}

void CaptureSaved(SaveExtensionGameplay::ChunkMutationList& mutations)
{
    // (Before the ground has begun the save's own chunk is still the truth of it.)
    const env::GroundWetFrame* wet = g_pGameLevel ? env::services().ground.Ground() : nullptr;
    if (!wet)
        return;
    const shared_str name = g_pGameLevel->name();
    auto it = s_grounds.find(name);
    if (it == s_grounds.end())
    {
        u16 number = 0;
        while (std::find(s_ground_numbers.begin(), s_ground_numbers.end(), number) != s_ground_numbers.end())
            ++number;
        s_ground_numbers.push_back(number);
        it = s_grounds.emplace(name, SavedGroundOf{number, {}}).first;
    }
    mutations.push_back({{SaveExtensionChunkIds::GroundWetFamily | it->second.number, kGroundVersion, 0, {}}, kGroundVersion, false,
        [name, now = *wet, drift = env::services().wind.State().cloud_ofs, game_ms = g_pGameLevel->GetEnvironmentGameTime()](
            xr_vector<u8>& payload) {
            payload.assign(name.c_str(), name.c_str() + name.size() + 1);
            Write(env::save_ground(now, drift, game_ms), payload);
            return true;
        }});
}

// ---- the bytes --------------------------------------------------------------------------------------------------

void Write(const env::SavedGround& ground, xr_vector<u8>& payload)
{
    const env::GroundPlan& plan = ground.plan;
    SaveBytes::Writer writer(payload);
    writer.write(ground.game_ms);
    writer.write(plan.corner.x);
    writer.write(plan.corner.y);
    writer.write(plan.cell);
    writer.write(u16(plan.width));
    writer.write(u16(plan.depth));
    writer.write(ground.drift.x);
    writer.write(ground.drift.y);
    writer.write(u8(clampr(ground.look, 0.f, 1.f) * 255.f + 0.5f));

    // A cell is much like the one beside it: what differs between them packs far better than they do.
    xr_vector<u8> packed;
    if (!ground.cells.empty())
    {
        const size_t width = size_t(plan.width);
        xr_vector<u8> rows(ground.cells.size());
        for (size_t i = 0; i < rows.size(); ++i)
            rows[i] = u8(ground.cells[i] - (i % width ? ground.cells[i - 1] : 0));
        packed.resize(rtc_csize(u32(rows.size())));
        packed.resize(rtc_compress(packed.data(), packed.size(), rows.data(), rows.size()));
    }
    writer.write(u32(packed.size()));
    writer.write(std::span<const u8>(packed));
}

bool Read(const std::span<const u8> payload, env::SavedGround& ground)
{
    env::GroundPlan& plan = ground.plan;
    SaveBytes::Reader reader(payload);
    u16 width, depth;
    u8 look;
    reader.read(ground.game_ms, plan.corner.x, plan.corner.y, plan.cell, width, depth, ground.drift.x, ground.drift.y, look);
    const std::span<const u8> packed = reader.bytes(reader.read<u32>());
    const bool numbers = _valid(plan.corner.x) && _valid(plan.corner.y) && _valid(plan.cell) && _valid(ground.drift.x) && _valid(ground.drift.y);
    if (!reader.good() || !reader.finished() || !numbers || plan.cell < 1.f || plan.cell > 64.f || !width || width > 256 || !depth || depth > 256)
        return false;
    plan.width = width;
    plan.depth = depth;
    ground.look = float(look) * (1.f / 255.f);
    ground.cells.clear();
    if (packed.empty())
        return true;
    ground.cells.resize(plan.Count() * 3);
    if (rtc_decompress(ground.cells.data(), ground.cells.size(), packed.data(), packed.size()) != ground.cells.size())
        return false;
    for (size_t i = 0; i < ground.cells.size(); ++i)
        if (i % width)
            ground.cells[i] = u8(ground.cells[i] + ground.cells[i - 1]);
    return true;
}
} // namespace GroundGame
