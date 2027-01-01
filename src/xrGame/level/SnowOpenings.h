// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The doorways, the gates and the low windows of a level's buildings, before which the ground's snow is trodden down
// (docs/dead-air/WINTER.md, "Entrances"): found by level rays from the foot of a covered building into it. The rays
// themselves are the caller's to cast.
#pragma once

#include "level/SnowGround.h"

#include "xrCore/_vector3d.h"

#include <array>

namespace snow
{
// A texel in the open beside a covered one: the rays that go from there under the cover, and how far each is free.
struct Front
{
    static constexpr u32 places = 3, heights = 5; // along the texel's side and over the ground

    int x{}, z{};
    u8 way{}; // of the four
    float y{}; // of what the snow lies on there
    std::array<std::array<float, heights>, places> free{};

    // `over` in metres over the ground.
    [[nodiscard]] Fvector from(const Grid& grid, u32 place, float over) const;
    [[nodiscard]] Fvector direction() const;
};

// configs\engine\snow_field.ltx. Lengths in metres.
struct OpeningNumbers
{
    float narrowest, widest, depth, entered;
    float trodden, sill, pad, rise;
    std::array<float, Front::heights> heights; // of the rays, upwards
    float reach; // of each
    float jamb, lean, slack;
    int wall_least, wall_most; // samples
    float step_before, step_behind;

    void Read(const Tuning::Section& in)
    {
        in(narrowest, "narrowest");
        in(widest, "widest");
        in(depth, "depth");
        in(entered, "entered");
        in(trodden, "trodden");
        in(sill, "sill");
        in(pad, "pad");
        in(rise, "rise");
        in(heights, "heights");
        in(reach, "reach", 0.1f, 50.f);
        in(jamb, "jamb");
        in(lean, "lean");
        in(slack, "slack");
        in(wall_least, "wall_least", 3);
        in(wall_most, "wall_most", 1);
        in(step_before, "step_before");
        in(step_behind, "step_behind");
    }
};
inline const Tuning::Table<OpeningNumbers> g_opening_numbers{"engine_snow_entrances"};

struct Opening
{
    Fvector2 at{};  // on the wall's line
    float depth{};  // the greatest the snow may have there
};

struct Openings
{
    xr_vector<Opening> samples; // every third of a texel along each
    u32 count{};
};

// `base` is what the ground's snow lies on, no_surface where nothing solid is; `roofed` 1 under a roof or a deck.
[[nodiscard]] xr_vector<Front> find_fronts(const Grid& grid, std::span<const float> base, std::span<const u8> roofed);
// `links` are the AI's (Links).
[[nodiscard]] Openings find_openings(const Grid& grid, std::span<const Front> fronts, std::span<const u8> roofed,
    std::span<const u8> links, const OpeningNumbers& numbers);
// SSnowField::clear.
[[nodiscard]] xr_vector<u8> clear_before(const Grid& grid, std::span<const Opening> openings, const OpeningNumbers& numbers);
} // namespace snow
