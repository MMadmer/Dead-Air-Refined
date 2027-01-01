// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The world light grid's layout and the test of a lamp against a cell, as the shaders compute them (r3\da_light_grid.h,
// r3\da_light_grid.cs): change both or neither (src/tests/shader_twins_tests.cpp). Apart from the renderer, for the tests.
#pragma once

#include "xrCore/xrCore.h"

#include <cmath>

namespace xray::render::light_grid
{
constexpr u32 kMaxLights = 256;
constexpr u32 kCellsX = 32, kCellsY = 16, kCellsZ = 32;
constexpr u32 kCells = kCellsX * kCellsY * kCellsZ; // of a level
constexpr u32 kLevels = 2;
constexpr float kCellSize[kLevels] = {2.f, 8.f};
constexpr u32 kWords = kMaxLights / 32; // of a cell's mask
constexpr u32 kNoCell = u32(-1);
constexpr float kCellRadius = 0.8661f; // of the sphere about a cell of 1 m: half its diagonal

// info[0] of a lamp.
enum LightFlags : u32
{
    kSpot = 1,
    kCarried = 2, // the player's own, held at the camera
    kBeam = 4, // a torch's computed beam (r3\da_torch_beam.h)
    kBeamWide = 8,
    kSeen = 16, // the camera sees what it lights: the only ones a pass without shadows takes
    kChanged = 32, // moved, turned, lit or recoloured since the frame before (the lamps that light the air alone)
};

struct Light
{
    Fvector4 pos; // world, 1 / range^2
    Fvector4 color; // with the lamp's LOD
    Fvector4 dir; // of a spot, the cosine of its half cone
    u32 info[4]; // the flags; in the air, as floats: the gain, 1 / the reach there^2 (DaAirLamp), the reach of the fixture, m
};
static_assert(sizeof(Light) == 64, "r3\\da_light_grid.h: DaGridLight");

// A level's first corner, on the lattice of its cells so that a lamp at rest keeps its cells while the camera moves, and
// 1 / the cell's size.
inline Fvector4 level_frame(const Fvector& camera, u32 level)
{
    const float size = kCellSize[level];
    const auto first = [size](float v, u32 cells) { return (std::floor(v / size) - float(cells / 2)) * size; };
    Fvector4 f;
    f.set(first(camera.x, kCellsX), first(camera.y, kCellsY), first(camera.z, kCellsZ), 1.f / size);
    return f;
}

// da_grid_cell: the cell that holds a point, the inner level's where it has one.
inline u32 cell_of(const Fvector& p, const Fvector4& inner, const Fvector4& outer)
{
    const Fvector4* const levels[kLevels] = {&inner, &outer};
    for (u32 level = 0; level < kLevels; ++level)
    {
        const Fvector4& f = *levels[level];
        const float x = (p.x - f.x) * f.w, y = (p.y - f.y) * f.w, z = (p.z - f.z) * f.w;
        if (x >= 0.f && y >= 0.f && z >= 0.f && x < float(kCellsX) && y < float(kCellsY) && z < float(kCellsZ))
            return level * kCells + u32(x) + kCellsX * (u32(y) + kCellsY * u32(z));
    }
    return kNoCell;
}

// Whether a lamp may light a point of the cell at `corner`: its sphere against the box, a spot's cone against the sphere
// about the box.
inline bool reaches(const Light& L, const Fvector& corner, float size)
{
    const auto outside = [size](float lo, float p) { return std::max(std::max(lo - p, p - lo - size), 0.f); };
    const float dx = outside(corner.x, L.pos.x), dy = outside(corner.y, L.pos.y), dz = outside(corner.z, L.pos.z);
    if ((dx * dx + dy * dy + dz * dz) * L.pos.w >= 1.f)
        return false;
    if (!(L.info[0] & kSpot) || L.dir.w <= 0.f)
        return true;
    const float radius = kCellRadius * size;
    const float vx = corner.x + 0.5f * size - L.pos.x, vy = corner.y + 0.5f * size - L.pos.y, vz = corner.z + 0.5f * size - L.pos.z;
    const float along = vx * L.dir.x + vy * L.dir.y + vz * L.dir.z;
    const float aside = std::sqrt(std::max(vx * vx + vy * vy + vz * vz - along * along, 0.f));
    const float sine = std::sqrt(std::max(1.f - L.dir.w * L.dir.w, 0.f));
    return along >= -radius && aside * L.dir.w - along * sine <= radius;
}
} // namespace xray::render::light_grid
