// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/Openness.h"

#include "VoxelTerrain.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrMaterialSystem/GameMtlLib.h"

#include <algorithm>
#include <atomic>
#include <span>

namespace env
{
namespace
{
// A question is asked over the asker's own capsule and the roughness of the ground.
constexpr float sky_above = 0.6f;
constexpr float wind_above = 0.8f;
// A roof covers a point from this far above it on, metres; less far, in part.
constexpr float cover_softness = 0.5f;
// The lee of an obstacle is whole for five of its heights downwind and gone after fifteen; it is looked for this far, m.
constexpr float lee_whole = 5.f, lee_gone = 15.f;
constexpr float lee_range = 12.f;
constexpr float lee_wind = 0.35f;
constexpr float leaves_wind = 0.45f;
// A slit under what stands on the ground that lets no wind through, m.
constexpr float slit = 0.3f;

// Texel centres stand at whole numbers of a grid.
struct RasterGrid
{
    float x0, z0, per_metre;
    int width, depth;
    float X(float x) const { return (x - x0) * per_metre; }
    float Z(float z) const { return (z - z0) * per_metre; }
    size_t At(int x, int z) const { return size_t(z) * size_t(width) + size_t(x); }
};

struct Corners
{
    float x[3], y[3], z[3];
    Corners(const RasterGrid& grid, const Fvector& a, const Fvector& b, const Fvector& c)
        : x{grid.X(a.x), grid.X(b.x), grid.X(c.x)}, y{a.y, b.y, c.y}, z{grid.Z(a.z), grid.Z(b.z), grid.Z(c.z)}
    {
    }
};

// Every texel centre under or over the triangle: write(index, the height of its plane there).
template <typename Write>
void raster_inside(const RasterGrid& grid, const Corners& t, const Write& write)
{
    const float area = (t.x[1] - t.x[0]) * (t.z[2] - t.z[0]) - (t.x[2] - t.x[0]) * (t.z[1] - t.z[0]);
    if (_abs(area) < 1e-6f)
        return;
    const auto [x_min, x_max] = std::minmax({t.x[0], t.x[1], t.x[2]});
    const auto [z_min, z_max] = std::minmax({t.z[0], t.z[1], t.z[2]});
    const auto [y_min, y_max] = std::minmax({t.y[0], t.y[1], t.y[2]});
    const int x0 = std::max(iCeil(x_min), 0), x1 = std::min(iFloor(x_max), grid.width - 1);
    const int z0 = std::max(iCeil(z_min), 0), z1 = std::min(iFloor(z_max), grid.depth - 1);
    const float inverse = 1.f / area;
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x)
        {
            float share[3];
            for (int k = 0; k < 3; ++k)
            {
                const int p = (k + 1) % 3, q = (k + 2) % 3;
                share[k] = ((t.x[q] - t.x[p]) * (float(z) - t.z[p]) - (float(x) - t.x[p]) * (t.z[q] - t.z[p])) * inverse;
            }
            if (share[0] < 0.f || share[1] < 0.f || share[2] < 0.f)
                continue;
            write(grid.At(x, z), std::clamp(share[0] * t.y[0] + share[1] * t.y[1] + share[2] * t.y[2], y_min, y_max));
        }
}

// Every texel whose square the triangle touches as seen from above, a wall's line of them included: write(index).
template <typename Write>
void raster_touched(const RasterGrid& grid, const Corners& t, const Write& write)
{
    const auto [x_min, x_max] = std::minmax({t.x[0], t.x[1], t.x[2]});
    const auto [z_min, z_max] = std::minmax({t.z[0], t.z[1], t.z[2]});
    const int x0 = std::max(iFloor(x_min + 0.5f), 0), x1 = std::min(iFloor(x_max + 0.5f), grid.width - 1);
    const int z0 = std::max(iFloor(z_min + 0.5f), 0), z1 = std::min(iFloor(z_max + 0.5f), grid.depth - 1);
    float nx[3], nz[3], low[3], high[3];
    for (int e = 0; e < 3; ++e)
    {
        const int f = (e + 1) % 3;
        nx[e] = t.z[e] - t.z[f];
        nz[e] = t.x[f] - t.x[e];
        const auto [least, most] =
            std::minmax({nx[e] * t.x[0] + nz[e] * t.z[0], nx[e] * t.x[1] + nz[e] * t.z[1], nx[e] * t.x[2] + nz[e] * t.z[2]});
        const float reach = 0.5f * (_abs(nx[e]) + _abs(nz[e]));
        low[e] = least - reach;
        high[e] = most + reach;
    }
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x)
        {
            bool touched = true;
            for (int e = 0; e < 3 && touched; ++e)
            {
                const float at = nx[e] * float(x) + nz[e] * float(z);
                touched = at >= low[e] && at <= high[e];
            }
            if (touched)
                write(grid.At(x, z));
        }
}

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
    const Fbox& box = source.bounds;
    const float side_x = box.vMax.x - box.vMin.x, side_z = box.vMax.z - box.vMin.z;
    texel = std::max(min_texel, std::max(side_x, side_z) / float(max_side - 2));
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
            const auto kind = triangle.material < source.kinds.size() ? source.kinds[triangle.material] : OpennessSource::solid;
            if (kind == OpennessSource::nothing)
                continue;
            const Fvector &a = source.vertices[triangle.verts[0]], &b = source.vertices[triangle.verts[1]],
                          &c = source.vertices[triangle.verts[2]];
            if (kind == OpennessSource::crown)
            {
                raster_inside(coarse, {coarse, a, b, c}, [&](size_t at, float y) { raise(parts[at].crown, pack(y)); });
                continue;
            }
            Fvector normal;
            normal.mknormal_non_normalized(a, b, c);
            const float length = normal.magnitude();
            if (length < 1e-8f)
                continue;
            const float up = normal.y / length;
            const bool under = up < -0.3f;
            raster_inside(fine, {fine, a, b, c}, [&](size_t at, float y) {
                raise(roof[at], pack(y));
                if (under)
                    raise(ceiling[at], pack(y));
            });
            if (!under && up < 0.3f)
            {
                const Height foot = pack(std::min({a.y, b.y, c.y})), top = pack(std::max({a.y, b.y, c.y}));
                raster_touched(coarse, {coarse, a, b, c}, [&](size_t at) {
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
    const int clear = iCeil(slit / step);
    blocks.resize(parts.size());
    xr_parallel_for("wind: walls", TaskRange<int>(0, block_depth), [&](const TaskRange<int>& rows) {
        for (int z = rows.begin(); z != rows.end(); ++z)
            for (int x = 0; x < block_width; ++x)
            {
                const Parts& p = parts[coarse.At(x, z)];
                const size_t at = fine.At(x * 2, z * 2);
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
                blocks[coarse.At(x, z)] = second.high ? Block{second.low, second.high, first.high, p.crown} :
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
    const auto covered = [&](int x, int z) {
        if (x < 0 || z < 0 || x >= width || z >= depth)
            return 0.f;
        const Height value = roof[size_t(z) * size_t(width) + size_t(x)];
        return value ? share((Unpack(value) - pos.y) / cover_softness) : 0.f;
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
    const Fvector at{pos.x, pos.y + sky_above, pos.z};
    const float cover = map->CoverAt(at);
    return 1.f - (terrain ? std::max(cover, share((terrain_height(*this, at.x, at.z) - at.y) / cover_softness)) : cover);
}

float OpennessFrame::Wind(const Fvector& pos, float heading, float sky) const
{
    if (sky <= 0.f)
        return 0.f;

    // Upwind from the point, a block at a time: whatever holds the wind at its height.
    const float y = pos.y + wind_above;
    const float dx = -_sin(heading), dz = -_cos(heading);
    const float stride = 2.f * map->texel;
    const Fvector2 here = map->BlockPlace(pos.x, pos.z);
    const float level = map->Pack(y);
    float shelter = 0.f;
    const auto stand = [&](float top, float distance) {
        shelter = std::max(shelter, share((lee_gone - distance / std::max(top - y, 1e-3f)) / (lee_gone - lee_whole)));
    };
    for (float step = 0.5f; step * stride < lee_range && shelter < 1.f; step += 1.f)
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
    const bool leaves = over && over->crown && map->Unpack(over->crown) > y + 1.f;
    return sky * (1.f + (lee_wind - 1.f) * shelter) * (leaves ? leaves_wind : 1.f);
}

void Openness::Load(const CDB::MODEL& model, const Fbox& bounds)
{
    OpennessMap map;
    map.Bake({model.get_verts(), model.get_tris(), u32(model.get_tris_count()), bounds, kinds_of_materials()});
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
