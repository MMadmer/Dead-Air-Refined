// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where the volumes of effects cast their shadow: the map across the sun's light, which volumes come into it, and the layers
// of smoke its texels hold, as the shaders have them (r3\da_smoke_shadow.h, r3\da_effect_volume_shade.cs): change both or
// neither. Apart from the renderer, for the tests.
#pragma once

#include "xrCore/Tuning.h"
#include "xrCore/xrCore.h"
#include "xrCore/_plane.h"
#include "xrEffects/Program/Grid.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace xray::render::smoke
{
// The space of the light: x and y across it, z along it.
struct LightSpace
{
    Fvector right, up, along;

    explicit LightSpace(const Fvector& way)
    {
        along.set(way).normalize();
        const Fvector upright = std::abs(along.y) < 0.99f ? Fvector{0, 1, 0} : Fvector{1, 0, 0};
        right.crossproduct(upright, along).normalize();
        up.crossproduct(along, right);
    }
    Fvector to(const Fvector& place) const { return {place.dotproduct(right), place.dotproduct(up), place.dotproduct(along)}; }
    Fvector from(const Fvector& place) const { return Fvector().mul(right, place.x).mad(up, place.y).mad(along, place.z); }
};

struct Range
{
    Fvector least{flt_max, flt_max, flt_max}, greatest{-flt_max, -flt_max, -flt_max};

    void take(const Range& other)
    {
        least.min(other.least);
        greatest.max(other.greatest);
    }
    float width() const { return std::max(greatest.x - least.x, greatest.y - least.y); }
};

inline Range range_of(const effects::GridBox& box, const LightSpace& space)
{
    Range range;
    range.least = range.greatest = space.to(box.corner);
    for (const Fvector* const edge : {&box.x, &box.y, &box.z})
    {
        const Fvector way = space.to(*edge);
        for (u32 axis = 0; axis < 3; ++axis)
            (way[axis] < 0 ? range.least : range.greatest)[axis] += way[axis];
    }
    return range;
}

// A volume that may cast.
struct Caster
{
    u32 volume = 0;
    float size = 0;  // the part of the picture's height it takes
    float metres = 0; // of a cell
    Range range;
    bool on_map = false;
};

// How much of a volume so great in the picture casts: nothing of one of the least size, all of one twice as great.
inline float share_of(const float size, const float least) { return std::clamp(size / least - 1.f, 0.f, 1.f); }

// The greatest in the picture stay, and of them those come onto the map that it has room for together.
inline void choose(std::vector<Caster>& casters, const size_t most, const float widest)
{
    std::ranges::sort(casters, [](const Caster& a, const Caster& b) { return a.size != b.size ? a.size > b.size : a.volume < b.volume; });
    if (casters.size() > most)
        casters.resize(most);
    Range all;
    for (Caster& it : casters)
    {
        Range joined = all;
        joined.take(it.range);
        it.on_map = joined.width() <= widest;
        if (it.on_map)
            all = joined;
    }
}

// configs\engine\smoke_shadow_map.ltx: metres of a texel.
struct TexelSizes
{
    float finest, coarsest;

    void Read(const Tuning::Section& in)
    {
        in(finest, "finest", 0.001f);
        in(coarsest, "coarsest", finest);
    }
};
inline const Tuning::Table<TexelSizes> g_texel_sizes{"engine_smoke_shadow_map"};

// The map: a square of `side` texels.
struct Map
{
    static constexpr float margin = 2; // texels round what casts, for those the reading mixes

    float texel = 1;
    u32 side = 1;
    Fvector corner{}; // in the space of the light, z: where the way along it begins

    // The widest that has room on it.
    static float widest(const u32 texels) { return g_texel_sizes->coarsest * (float(texels) - 2 * margin - 1); }

    // Round all that casts. `metres`: how fine the smoke is. The size of a texel has few steps and the texels stay on one
    // lattice, so a shadow at rest does not swim while the smoke or the camera moves.
    Map(const Range& range, const float metres, const u32 map_side) : side(map_side)
    {
        const float coarsest = g_texel_sizes->coarsest;
        const float wanted =
            std::max(range.width() / (float(side) - 2 * margin - 1), std::clamp(metres, g_texel_sizes->finest, coarsest));
        texel = std::min(std::exp2(std::ceil(std::log2(wanted) * 2 - 1e-3f) * 0.5f), coarsest);
        const auto first = [this](const float at) { return (std::floor(at / texel) - margin) * texel; };
        corner = {first(range.least.x), first(range.least.y), (range.least.z + range.greatest.z) * 0.5f};
    }

    // The world -> uv and metres along the light.
    Fmatrix matrix(const LightSpace& space) const
    {
        const float scale = 1 / (texel * float(side));
        Fmatrix it;
        it.identity();
        it.i.set(space.right.x * scale, space.up.x * scale, space.along.x);
        it.j.set(space.right.y * scale, space.up.y * scale, space.along.y);
        it.k.set(space.right.z * scale, space.up.z * scale, space.along.z);
        it.c.set(-corner.x * scale, -corner.y * scale, -corner.z);
        return it;
    }

    // The texels a box covers.
    Irect rect(const Range& range) const
    {
        const auto at = [this](const float place, const float from) { return std::clamp((place - from) / texel, 0.f, float(side)); };
        return Irect{}.set(int(at(range.least.x, corner.x)), int(at(range.least.y, corner.y)), int(std::ceil(at(range.greatest.x, corner.x))),
            int(std::ceil(at(range.greatest.y, corner.y))));
    }
};

// Without smoke: every place of the world is outside the map.
inline Fmatrix nowhere()
{
    Fmatrix it;
    it.identity();
    it.i.set(0, 0, 0);
    it.j.set(0, 0, 0);
    it.k.set(0, 0, 0);
    it.c.set(-1, -1, 0);
    return it;
}

// Whether a ball or the shadow behind it, `reach` metres along the light, may be in sight. The fronts of the sides look out, as a
// CFrustum has them.
inline bool in_sight(const Fvector& middle, const float radius, const Fvector& along, const float reach, const Fplane* sides, const size_t count)
{
    return std::none_of(sides, sides + count,
        [&](const Fplane& side) { return side.classify(middle) + std::min(side.n.dotproduct(along) * reach, 0.f) > radius; });
}

// The smoke in the air over the view: cells of the picture's tiles and of slices, which grow with the square of their number
// (r3\da_froxel.h).
struct Air
{
    static constexpr u32 tile = 16, slices = 64, group = 4; // pixels, cells, cells of a thread group
    struct Part
    {
        std::array<u32, 3> first{}, groups{};
    };

    // The whole groups that hold a rectangle of the picture's cells and view depths between two; none when it is all nearer or
    // farther than the air goes. `nearest` and `reach`: where the air begins and how far it goes on from there.
    static Part part(const Irect& cells, const float from, const float to, const float nearest, const float reach)
    {
        const auto slice = [&](const float depth) { return std::sqrt(std::clamp((depth - nearest) / reach, 0.f, 1.f)) * float(slices); };
        const std::array<int, 3> least{cells.lt.x, cells.lt.y, int(slice(from))}, greatest{cells.rb.x, cells.rb.y, int(std::ceil(slice(to)))};
        Part it;
        for (u32 axis = 0; axis < 3; ++axis)
        {
            if (greatest[axis] <= least[axis])
                return {};
            it.first[axis] = u32(least[axis]) / group * group;
            it.groups[axis] = (u32(greatest[axis]) - it.first[axis] + group - 1) / group;
        }
        return it;
    }
};

// What a texel holds: how much smoke is on the line and between which places along the light it lies evenly.
struct Layer
{
    float depth = 0, begin = 0, end = 0;

    // The optical depth before a place.
    float before(const float at) const { return depth * std::clamp((at - begin) / std::max(end - begin, 0.1f), 0.f, 1.f); }
};

// Two layers as one that has the depth, the middle and the spread of both.
inline Layer joined(const Layer& a, const Layer& b)
{
    const float depth = a.depth + b.depth, share_a = a.depth / depth, share_b = b.depth / depth;
    const float middle_a = (a.begin + a.end) * 0.5f, middle_b = (b.begin + b.end) * 0.5f, middle = share_a * middle_a + share_b * middle_b;
    const auto spread = [middle](const Layer& of, const float its) { return (of.end - of.begin) * (of.end - of.begin) / 12 + (its - middle) * (its - middle); };
    const float reach = std::sqrt(3 * (share_a * spread(a, middle_a) + share_b * spread(b, middle_b)));
    return {depth, std::max(middle - reach, std::min(a.begin, b.begin)), std::min(middle + reach, std::max(a.end, b.end))};
}

// The part of the light that comes through.
inline float through(const float depth) { return std::max(std::exp(-depth), 0.6f * std::exp(-0.3f * depth)); }
} // namespace xray::render::smoke
