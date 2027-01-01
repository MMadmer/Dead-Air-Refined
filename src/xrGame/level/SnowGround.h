// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground of a level for its snow (docs/dead-air/WINTER.md, "The level bake"), found in what the sky sees of the
// level: the surface open country goes on over, however far off it lies the heights that level.details keeps, and what
// stands over it. Nothing here knows a level: arrays go in and come out.
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Tuning.h"
#include "xrCore/_vector2.h"

#include <span>

namespace snow
{
constexpr float no_surface = -1e30f; // a height where there is nothing solid

// Square texels over a level, seen from above.
struct Grid
{
    int nx{}, nz{};
    float x0{}, z0{}, texel{1.f};
    [[nodiscard]] size_t size() const { return size_t(nx) * size_t(nz); }
    [[nodiscard]] size_t at(int x, int z) const { return size_t(z) * size_t(nx) + size_t(x); }
    [[nodiscard]] bool has(int x, int z) const { return x >= 0 && z >= 0 && x < nx && z < nz; }
    [[nodiscard]] float cx(int x) const { return x0 + (float(x) + 0.5f) * texel; }
    [[nodiscard]] float cz(int z) const { return z0 + (float(z) + 0.5f) * texel; }
    // World to texel-index space where index i sits exactly on the centre of texel i.
    [[nodiscard]] float fx(float wx) const { return (wx - x0) / texel - 0.5f; }
    [[nodiscard]] float fz(float wz) const { return (wz - z0) / texel - 0.5f; }
};

template <typename F>
void parallel_rows(int nz, const F& fn)
{
    xr_parallel_for("snow: bake", TaskRange<size_t>(0, size_t(nz)), [&](const TaskRange<size_t>& r) {
        for (size_t z = r.begin(); z != r.end(); ++z)
            fn(int(z));
    });
}

// Where the level's AI goes from a texel to the next one in x and in z: from the texel's highest node to the highest of
// the other, and from the lowest to the lowest.
enum Links : u8
{
    links_high_x = 1 << 0,
    links_high_z = 1 << 1,
    links_low_x = 1 << 2,
    links_low_z = 1 << 3,
};

// The level from above, a number for every texel of the grid.
struct SkyView
{
    std::span<const float> top;         // the highest solid surface at the texel's centre
    std::span<const Fvector2> slope;    // how it rises there, metres a metre in x and in z
    std::span<const float> high;        // the highest one anywhere in the texel
    std::span<const Fvector2> high_at;  // and the place of it
    std::span<const float> floor;       // the lowest solid surface facing up at the centre
    std::span<const Fvector2> terrain;  // the span of heights the level's description gives its ground, x over y: none
    std::span<const float> walk;        // the highest place the AI stands on
    std::span<const u8> links;          // Links
};

// configs\engine\snow_field.ltx. Lengths in metres.
struct GroundNumbers
{
    float slope, agree, kerb, object_area, terrace, room;
    float told_within, told_exactly, told_beneath;
    u32 roof_edge, roof_falls, evened;

    void Read(const Tuning::Section& in)
    {
        in(slope, "slope");
        in(agree, "agree");
        in(kerb, "kerb");
        in(object_area, "object_area");
        in(terrace, "terrace");
        in(room, "room");
        in(told_within, "told_within");
        in(told_exactly, "told_exactly", 0.f);
        in(told_beneath, "told_beneath");
        in(roof_edge, "roof_edge", 0, 16);
        in(roof_falls, "roof_falls", 1, 1000);
        in(evened, "evened", 0, 1024);
    }
};
inline const Tuning::Table<GroundNumbers> g_ground_numbers{"engine_snow_land"};

struct Ground
{
    xr_vector<float> height;  // the ground everywhere: the surface itself where the sky sees it, else the one under it
    xr_vector<u8> stands;     // 1 where something stands over the ground by more than da_snow_cover_over
    u32 texels{}, parts{};    // of the ground the sky sees, and how many pieces it is in
    u32 elevated{};           // texels of roofs, decks and objects
};

[[nodiscard]] Ground find_ground(const Grid& grid, const SkyView& sky, const GroundNumbers& numbers);
} // namespace snow
