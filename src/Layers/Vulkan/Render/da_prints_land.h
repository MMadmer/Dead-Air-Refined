// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The land under the prints in soft ground (da_prints.cpp; docs/dead-air/SNOW.md, "Prints in soft ground") as the processor
// knows it: which tiles of the maps hold prints, how deep at most, and how long the wet ground has flowed since a tile was
// last worked on. What closes a print is a fall by the same share in the same time, so a tile that waited for an hour is
// brought up to date in one step, and one nobody sees costs nothing. No device in here.
#pragma once

#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_vector.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace xray::render::prints
{
// (DA_PR_CAP and DA_PR_SLOPE of r3\da_prints_common.h)
constexpr float k_cap = 0.12f;       // m, the deepest print the maps hold
constexpr float k_slope_cap = 2.f;   // metres a metre, the steepest slope the terrain's texture holds
constexpr float k_seen = 0.002f;     // m, less is no print
constexpr float k_gone = 0.0008f;    // m, and what it closes to at last
constexpr float k_half_life = 300.f; // seconds of soaked ground that close half of a print
constexpr float k_step = 2.f;        // seconds of soaked ground between two steps of a tile

// How fast the ground flows, 1 when it is soaked: hardly at all once it is dry - the wind and the crumbs alone -, not at
// all when it is frozen.
inline float flow(float soak, float thaw)
{
    const float wet = std::clamp(soak, 0.f, 1.f);
    return (0.01f + 0.99f * wet * wet) * std::clamp(thaw, 0.f, 1.f);
}

// The share of a print's depth left, and how far its texels have run together (the weight of one 3 x 3 blur).
inline float left_after(float seconds) { return std::exp2(-std::max(seconds, 0.f) / k_half_life); }
inline float run_after(float seconds) { return std::clamp(0.015f * seconds, 0.f, 0.6f); }

// Where the water stands in the prints, metres under the ground round them, by the standing water of the puddles (0..1):
// the deepest fill first.
inline float water_level(float standing) { return 0.045f - 0.033f * std::clamp(standing, 0.f, 1.f); }
// And how much of it there is to be seen: none in ground that drinks it.
inline float water_share(float standing, float soak)
{
    return std::clamp(standing * 6.f, 0.f, 1.f) * std::clamp((soak - 0.35f) / 0.45f, 0.f, 1.f);
}

class Land
{
public:
    struct Due
    {
        u32 tile;
        float seconds; // since it was worked on
        bool gone;     // nothing of it is to be seen: it is cleared and forgotten
    };

private:
    struct Tile
    {
        float depth;   // m, no print of it was deeper when it was worked on
        double worked; // on the clock below
    };
    xr_flat_hash_map<u32, Tile> m_tiles;
    // Seconds of soaked ground: dry ground adds a hundredth of a frame at a time.
    double m_clock{};
    double m_walked{}; // when step() last went over the tiles,
    bool m_more{};     // and whether it left some

    static constexpr float soon = 0.25f * k_step;
    [[nodiscard]] float waited(const Tile& tile) const { return float(m_clock - tile.worked); }
    [[nodiscard]] float depth_now(const Tile& tile) const { return tile.depth * left_after(waited(tile)); }

public:
    [[nodiscard]] bool empty() const { return m_tiles.empty(); }
    [[nodiscard]] u32 size() const { return u32(m_tiles.size()); }
    [[nodiscard]] bool holds(u32 tile) const { return m_tiles.contains(tile); }

    void clear()
    {
        m_tiles.clear();
        m_clock = m_walked = 0.;
        m_more = false;
    }
    void advance(float seconds, float flowing)
    {
        if (!empty())
            m_clock += double(seconds * flowing);
    }

    // A print in a tile. Where a tile far away was not brought up to date first, its older prints stand a little longer
    // than they would have.
    void press(u32 tile, float depth)
    {
        const auto [known, fresh] = m_tiles.try_emplace(tile, Tile{depth, m_clock});
        if (fresh)
            return;
        Tile& old = known->second;
        if (waited(old) > soon)
            old = {depth_now(old), m_clock};
        old.depth = std::max(old.depth, depth);
    }

    // A tile that is about to be pressed or seen, brought up to date first; false when there is nothing to do.
    bool settle(u32 tile, Due& due)
    {
        const auto known = m_tiles.find(tile);
        if (known == m_tiles.end() || waited(known->second) <= soon)
            return false;
        due = {tile, waited(known->second), false};
        known->second = {depth_now(known->second), m_clock};
        return true;
    }

    // Adds the tiles whose step has come until there are `most`; is_near(tile) says which are worked on, the others wait
    // until they are near or gone.
    template <typename Near>
    void step(Near&& is_near, size_t most, xr_vector<Due>& out)
    {
        if (!m_more && m_clock - m_walked < 0.1 * k_step)
            return;
        m_walked = m_clock;
        for (auto tile = m_tiles.begin(); tile != m_tiles.end() && out.size() < most;)
        {
            const float seconds = waited(tile->second);
            const float depth = seconds < k_step ? k_cap : depth_now(tile->second);
            const bool gone = depth < k_gone;
            if (!gone && (seconds < k_step || !is_near(tile->first)))
            {
                ++tile;
                continue;
            }
            out.push_back({tile->first, seconds, gone});
            if (gone)
            {
                tile = m_tiles.erase(tile);
                continue;
            }
            tile->second = {depth, m_clock};
            ++tile;
        }
        m_more = out.size() >= most;
    }

    // Forgets the tiles the maps have left behind.
    template <typename Kept>
    void keep(Kept&& kept)
    {
        for (auto tile = m_tiles.begin(); tile != m_tiles.end();)
            tile = kept(tile->first) ? std::next(tile) : m_tiles.erase(tile);
    }
};
} // namespace xray::render::prints
