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
// Lengths in metres.
struct OpeningNumbers
{
    float narrowest = 0.6f, widest = 5.f; // along the wall; a wider one is a side the building has not
    float depth = 1.f;     // the least room behind the wall's line
    float entered = 0.4f;  // the same where the level's AI walks in
    float trodden = 0.08f; // the depth of the snow at a door
    float sill = 0.1f;     // the snow under a window ends that far under its sill
    float pad = 1.2f;      // as deep as that all round the opening, and from there on
    float rise = 0.35f;    // more with every metre
};

// A texel in the open beside a covered one: the rays that go from there under the cover, and how far each is free.
struct Front
{
    static constexpr u32 places = 3; // along the texel's side
    static constexpr std::array heights{0.15f, 0.3f, 0.45f, 0.65f, 0.9f}; // over the ground
    static constexpr float reach = 4.5f;

    int x{}, z{};
    u8 way{}; // of the four
    float y{}; // of what the snow lies on there
    std::array<std::array<float, heights.size()>, places> free{};

    [[nodiscard]] Fvector from(const Grid& grid, u32 place, u32 height) const;
    [[nodiscard]] Fvector direction() const;
};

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
