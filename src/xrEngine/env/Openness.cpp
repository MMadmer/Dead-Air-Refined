// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/Openness.h"
#include "env/TopRaster.h"

#include "VoxelTerrain.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Tuning.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <algorithm>
#include <atomic>
#include <span>

namespace env
{
namespace
{
struct OpennessLaw
{
    int most_texels, ground_looks;
    float least_texel, leans, slit, over_point, covers_over, under_sky;
    void Read(const Tuning::Section& in)
    {
        in(most_texels, "most_texels", 16, 16384);
        in(least_texel, "least_texel", 0.01f);
        in(leans, "leans", 0.f, 1.f);
        in(slit, "slit", 0.f);
        in(over_point, "over_point");
        in(covers_over, "covers_over", 0.001f);
        in(under_sky, "under_sky");
        in(ground_looks, "ground_looks", 1, 64);
    }
};
const Tuning::Table<OpennessLaw> g_openness{"engine_openness"};

struct OpennessWind
{
    float over_point, lee_whole, lee_gone, looks_for, in_lee, under_leaves, leaves_over;
    void Read(const Tuning::Section& in)
    {
        in(over_point, "over_point");
        in(lee_whole, "lee_whole", 0.f);
        in(lee_gone, "lee_gone", lee_whole + 0.001f);
        in(looks_for, "looks_for", 0.f, 1000.f);
        in(in_lee, "in_lee", 0.f, 1.f);
        in(under_leaves, "under_leaves", 0.f, 1.f);
        in(leaves_over, "leaves_over");
    }
};
const Tuning::Table<OpennessWind> g_openness_wind{"engine_openness_wind"};

struct OpennessSun
{
    float over_point, nearest, farther, through_leaves;
    int looks;
    void Read(const Tuning::Section& in)
    {
        in(over_point, "over_point");
        in(looks, "looks", 0, 1000);
        in(nearest, "nearest");
        in(farther, "farther");
        in(through_leaves, "through_leaves", 0.f, 1.f);
    }
};
const Tuning::Table<OpennessSun> g_openness_sun{"engine_openness_sun"};

// Texel centres stand at whole numbers of a grid.
struct RasterGrid
{
    float x0, z0, per_metre;
    int nx, nz;
    float fx(float x) const { return (x - x0) * per_metre; }
    float fz(float z) const { return (z - z0) * per_metre; }
    size_t at(int x, int z) const { return size_t(z) * size_t(nx) + size_t(x); }
};

using Height = OpennessMap::Height;

void raise(Height& cell, Height value)
{
    std::atomic_ref<Height> shared(cell);
    Height held = shared.load(std::memory_order_relaxed);
    while (held < value && !shared.compare_exchange_weak(held, value, std::memory_order_relaxed)) {}
}
// (0 stands for nothing yet.)
void lower(Height& cell, Height value)
{
    std::atomic_ref<Height> shared(cell);
    Height held = shared.load(std::memory_order_relaxed);
    while ((!held || held > value) && !shared.compare_exchange_weak(held, value, std::memory_order_relaxed)) {}
}

float share(float value) { return std::clamp(value, 0.f, 1.f); }

// The whole number at or under a value no greater than an int holds.
int whole(float value)
{
    const int cut = int(value);
    return cut - int(value < float(cut));
}

// The terrain's surface at a place; far below everything beside it.
float terrain_height(const OpennessFrame& frame, float x, float z)
{
    const Fbox& box = frame.terrain_box;
    const bool inside = frame.terrain && x >= box.vMin.x && x <= box.vMax.x && z >= box.vMin.z && z <= box.vMax.z;
    return inside ? vox_height_at(frame.terrain.get(), x, z) : -flt_max;
}

xr_vector<OpennessSource::Kind> kinds_of_materials()
{
    xr_vector<OpennessSource::Kind> kinds(GMLib.CountMaterial(), OpennessSource::solid);
    for (u32 i = 0; i < kinds.size(); ++i)
        if (const SGameMtl* material = GMLib.GetMaterialByIdx(u16(i)); material && material->Flags.test(SGameMtl::flPassable))
            kinds[i] = material->Flags.test(SGameMtl::flLiquid) ? OpennessSource::nothing : OpennessSource::crown;
    return kinds;
}
} // namespace

void OpennessMap::Bake(const OpennessSource& source)
{
    *this = {};
    if (!source.count || !source.bounds.is_valid())
        return;
    const OpennessLaw& law = *g_openness;
    const float leans = law.leans;
    const Fbox& box = source.bounds;
    const float side_x = box.vMax.x - box.vMin.x, side_z = box.vMax.z - box.vMin.z;
    texel = std::max(law.least_texel, std::max(side_x, side_z) / float(law.most_texels - 2));
    corner.set(box.vMin.x, box.vMin.z);
    // (Even, so that every block is whole.)
    width = (iCeil(side_x / texel) + 2) & ~1;
    depth = (iCeil(side_z / texel) + 2) & ~1;
    base = box.vMin.y;
    step = std::max(0.01f, (box.vMax.y - box.vMin.y) / 65000.f);
    block_width = width / 2;
    block_depth = depth / 2;

    const RasterGrid fine{corner.x, corner.y, 1.f / texel, width, depth};
    const RasterGrid coarse{corner.x + 0.5f * texel, corner.y + 0.5f * texel, 0.5f / texel, block_width, block_depth};
    const auto pack = [&](float y) { return Height(std::clamp(iFloor((y - base) / step + 0.5f), 0, 65533) + 1); };

    roof.assign(size_t(width) * size_t(depth), 0);
    xr_vector<Height> ceiling(roof.size(), 0); // the highest underside
    // What stands in a block: the foot and the top of its walls, the top of the leaves.
    struct Parts
    {
        Height foot, wall, crown;
    };
    xr_vector<Parts> parts(size_t(block_width) * size_t(block_depth), Parts{});
    xr_parallel_for("wind: roofs", TaskRange<u32>(0, source.count), [&](const TaskRange<u32>& range) {
        for (u32 i = range.begin(); i != range.end(); ++i)
        {
            const CDB::TRI& triangle = source.triangles[i];
            const auto kind = triangle.face.material < source.kinds.size() ? source.kinds[triangle.face.material] : OpennessSource::solid;
            if (kind == OpennessSource::nothing)
                continue;
            const Fvector &a = source.vertices[triangle.verts[0]], &b = source.vertices[triangle.verts[1]],
                          &c = source.vertices[triangle.verts[2]];
            if (kind == OpennessSource::crown)
            {
                raster_centres(coarse, a, b, c, [&](size_t at, float y) { raise(parts[at].crown, pack(y)); });
                continue;
            }
            Fvector normal;
            normal.mknormal_non_normalized(a, b, c);
            const float length = normal.magnitude();
            if (length < 1e-8f)
                continue;
            const float up = normal.y / length;
            const bool under = up < -leans;
            raster_centres(fine, a, b, c, [&](size_t at, float y) {
                raise(roof[at], pack(y));
                if (under)
                    raise(ceiling[at], pack(y));
            });
            if (!under && up < leans)
            {
                const Height foot = pack(std::min({a.y, b.y, c.y})), top = pack(std::max({a.y, b.y, c.y}));
                raster_cover(coarse, a, b, c, [&](size_t at) {
                    lower(parts[at].foot, foot);
                    raise(parts[at].wall, top);
                });
            }
        }
    });

    // The wind is held by the walls and by all matter between the topmost surface and the highest hollow under it: the
    // whole ground, or no more than the deck of a bridge. What touches is one span; of the spans apart the two lowest are
    // kept, where people live.
    struct Span
    {
        Height low, high;
    };
    const int clear = iCeil(law.slit / step);
    blocks.resize(parts.size());
    xr_parallel_for("wind: walls", TaskRange<int>(0, block_depth), [&](const TaskRange<int>& rows) {
        for (int z = rows.begin(); z != rows.end(); ++z)
            for (int x = 0; x < block_width; ++x)
            {
                const Parts& p = parts[coarse.at(x, z)];
                const size_t at = fine.at(x * 2, z * 2);
                Span spans[5];
                int count = 0;
                for (const size_t texel_at : {at, at + 1, at + width, at + width + 1})
                    if (roof[texel_at])
                        spans[count++] = {ceiling[texel_at], roof[texel_at]};
                if (p.wall)
                    spans[count++] = {p.foot, p.wall};
                std::sort(spans, spans + count, [](const Span& a, const Span& b) { return a.low < b.low; });

                Span first{}, second{};
                for (const Span& span : std::span(spans, size_t(count)))
                {
                    Span& last = second.high ? second : first;
                    if (!last.high)
                        last = span;
                    else if (int(span.low) <= int(last.high) + clear)
                        last.high = std::max(last.high, span.high);
                    else if (!second.high)
                        second = span;
                    else
                        break;
                }
                blocks[coarse.at(x, z)] = second.high ? Block{second.low, second.high, first.high, p.crown} :
                                                        Block{first.low, first.high, 0, p.crown};
            }
    });
}

float OpennessMap::CoverAt(const Fvector& pos) const
{
    const float fx = (pos.x - corner.x) / texel, fz = (pos.z - corner.y) / texel;
    if (!(fx >= -1.f && fz >= -1.f && fx < float(width) && fz < float(depth)))
        return 0.f;
    const int cx = whole(fx), cz = whole(fz);
    const float tx = fx - float(cx), tz = fz - float(cz);
    const float covers_over = g_openness->covers_over;
    const auto covered = [&](int x, int z) {
        if (x < 0 || z < 0 || x >= width || z >= depth)
            return 0.f;
        const Height value = roof[size_t(z) * size_t(width) + size_t(x)];
        return value ? share((Unpack(value) - pos.y) / covers_over) : 0.f;
    };
    return (covered(cx, cz) * (1.f - tx) + covered(cx + 1, cz) * tx) * (1.f - tz) +
        (covered(cx, cz + 1) * (1.f - tx) + covered(cx + 1, cz + 1) * tx) * tz;
}

Fvector2 OpennessMap::BlockPlace(float x, float z) const
{
    return {(x - corner.x) / (2.f * texel) + 0.25f, (z - corner.y) / (2.f * texel) + 0.25f};
}

const OpennessMap::Block* OpennessMap::BlockAt(const Fvector2& place) const
{
    if (!(place.x >= 0.f && place.y >= 0.f && place.x < float(block_width) && place.y < float(block_depth)))
        return nullptr;
    return &blocks[size_t(place.y) * size_t(block_width) + size_t(place.x)];
}

float OpennessFrame::Sky(const Fvector& pos) const
{
    if (!map)
        return 0.f;
    const OpennessLaw& law = *g_openness;
    const Fvector at{pos.x, pos.y + law.over_point, pos.z};
    const float cover = map->CoverAt(at);
    return 1.f - (terrain ? std::max(cover, share((terrain_height(*this, at.x, at.z) - at.y) / law.covers_over)) : cover);
}

bool OpennessFrame::UnderSky(const Fvector& pos) const { return Sky(pos) > g_openness->under_sky; }

float OpennessFrame::Wind(const Fvector& pos, float heading, float sky) const
{
    if (sky <= 0.f)
        return 0.f;

    const OpennessWind law = *g_openness_wind;
    // Upwind from the point, a block at a time: whatever holds the wind at its height.
    const float y = pos.y + law.over_point;
    const float dx = -_sin(heading), dz = -_cos(heading);
    const float stride = 2.f * map->texel;
    const Fvector2 here = map->BlockPlace(pos.x, pos.z);
    const float level = map->Pack(y);
    float shelter = 0.f;
    const auto stand = [&](float top, float distance) {
        shelter = std::max(shelter, share((law.lee_gone - distance / std::max(top - y, 1e-3f)) / (law.lee_gone - law.lee_whole)));
    };
    for (float step = 0.5f; step * stride < law.looks_for && shelter < 1.f; step += 1.f)
    {
        const float distance = step * stride;
        if (const OpennessMap::Block* block = map->BlockAt({here.x + dx * step, here.y + dz * step}))
        {
            if (block->ground && float(block->ground) > level)
                stand(map->Unpack(block->ground), distance);
            else if (block->high && float(block->high) > level && (!block->low || float(block->low) < level))
                stand(map->Unpack(block->high), distance);
        }
        if (!terrain)
            continue;
        if (const float top = terrain_height(*this, pos.x + dx * distance, pos.z + dz * distance); top > y)
            stand(top, distance);
    }

    const OpennessMap::Block* over = map->BlockAt(here);
    const bool leaves = over && over->crown && map->Unpack(over->crown) > y + law.leaves_over;
    return sky * (1.f + (law.in_lee - 1.f) * shelter) * (leaves ? law.under_leaves : 1.f);
}

Fvector OpennessFrame::OpenGround(float x, float z, float size) const
{
    const int looks = g_openness->ground_looks;
    float lowest = flt_max;
    for (int row = 0; row < looks; ++row)
        for (int column = 0; column < looks; ++column)
        {
            const float at_x = x + ((float(column) + 0.5f) / float(looks) - 0.5f) * size;
            const float at_z = z + ((float(row) + 0.5f) / float(looks) - 0.5f) * size;
            const int cx = whole((at_x - map->corner.x) / map->texel + 0.5f), cz = whole((at_z - map->corner.y) / map->texel + 0.5f);
            const bool inside = cx >= 0 && cz >= 0 && cx < map->width && cz < map->depth;
            const float solid = inside ? map->Unpack(map->roof[size_t(cz) * size_t(map->width) + size_t(cx)]) : -flt_max;
            if (const float height = std::max(solid, terrain_height(*this, at_x, at_z)); height > -flt_max)
                lowest = std::min(lowest, height);
        }
    return {x, lowest < flt_max ? lowest : map->base, z};
}

float OpennessFrame::Sun(const Fvector& pos, const Fvector& to_sun) const
{
    if (to_sun.y <= 0.f)
        return 0.f;
    const float flat = std::sqrt(to_sun.x * to_sun.x + to_sun.z * to_sun.z);
    if (flat < 1e-3f)
        return 1.f;

    const float dx = to_sun.x / flat, dz = to_sun.z / flat, rise = to_sun.y / flat;
    const Fvector2 here = map->BlockPlace(pos.x, pos.z);
    const float blocks = 0.5f / map->texel; // of a metre
    const OpennessSun law = *g_openness_sun;
    float light = 1.f, distance = law.nearest;
    for (int i = 0; i < law.looks; ++i, distance *= law.farther)
    {
        const float ray = pos.y + law.over_point + rise * distance;
        if (const OpennessMap::Block* block = map->BlockAt({here.x + dx * distance * blocks, here.y + dz * distance * blocks}))
        {
            const float level = map->Pack(ray);
            if (float(block->ground) > level || (float(block->high) > level && float(block->low) < level))
                return 0.f;
            if (float(block->crown) > level)
                light = law.through_leaves;
        }
        if (terrain && terrain_height(*this, pos.x + dx * distance, pos.z + dz * distance) > ray)
            return 0.f;
    }
    return light;
}

void Openness::Load(const CDB::MODEL& model, const Fbox& bounds)
{
    CTimer timer;
    timer.Start();
    OpennessMap map;
    map.Bake({model.get_verts(), model.get_tris(), u32(model.get_tris_count()), bounds, kinds_of_materials()});
    Msg("* [openness] %d x %d texels of %.2f m, %.0f ms", map.width, map.depth, map.texel, timer.GetElapsed_sec() * 1000.f);
    m_map = std::move(map);
    m_now.map = m_map.Valid() ? &m_map : nullptr;
}

void Openness::Reset()
{
    m_now = {};
    m_map = {};
}

void Openness::Follow(const CVoxelTerrain& ground)
{
    // A field is never changed, an edit makes another; the one that is held here keeps its address from any other.
    if (ground.Field() == m_now.terrain.get())
        return;
    m_now.terrain = {ground.Acquire(), [](const vox_field* field) {
                         if (field)
                             vox_release(field);
                     }};
    m_now.terrain_box = ground.Box();
}
} // namespace env
