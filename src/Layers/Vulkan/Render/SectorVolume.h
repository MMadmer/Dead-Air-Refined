// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sectors a thing stands in, told from the portals alone: what its sphere reaches through, and what its way led
// through. A level's portals are given by portals_of(sector, visit), which visits each portal of a sector as a PortalSide.
#pragma once

#include "xrCDB/Frustum.h"
#include "xrCDB/ISpatial.h"
#include "xrCore/Tuning.h"

#include <bit>
#include <span>

namespace xray::render
{
// configs\engine\level_sectors.ltx.
struct LevelSectors
{
    float look, still, step, things_within;
    float portal_frame; // a portal's edge lies in the wall: a way through the wall this near to it passes through the portal

    void Read(const Tuning::Section& in)
    {
        in(look, "look", EPS);
        in(still, "still", 0.f);
        in(step, "step", 0.f);
        in(portal_frame, "portal_frame", 0.f);
        in(things_within, "things_within", 0.f);
    }
};
inline const Tuning::Table<LevelSectors> g_level_sectors{"engine_level_sectors"};

// The bounds of a sector's portals, four side by side: the open air has a hundred of them, and a thing is near to one or
// to none.
class PortalBounds
{
    struct alignas(16) Four
    {
        float x[4], y[4], z[4], radius[4];
    };
    xr_vector<Four> m_fours;
    u32 m_count{};

public:
    void add(const Fsphere& bounds)
    {
        const u32 lane = m_count++ % 4;
        if (!lane)
        {
            // Nothing is as near to an empty place as its radius.
            Four& four = m_fours.emplace_back();
            for (u32 i = 0; i < 4; ++i)
            {
                four.x[i] = four.y[i] = four.z[i] = flt_max;
                four.radius[i] = 0.f;
            }
        }
        Four& four = m_fours.back();
        four.x[lane] = bounds.P.x;
        four.y[lane] = bounds.P.y;
        four.z[lane] = bounds.P.z;
        four.radius[lane] = bounds.R;
    }

    // fn(i) for each portal the sphere may touch, in the order they were added in.
    template <typename Fn>
    void touched(const Fsphere& sphere, Fn&& fn) const
    {
        const __m128 px = _mm_set1_ps(sphere.P.x), py = _mm_set1_ps(sphere.P.y), pz = _mm_set1_ps(sphere.P.z);
        const __m128 reach = _mm_set1_ps(sphere.R);
        for (u32 at = 0; at < m_fours.size(); ++at)
        {
            const Four& four = m_fours[at];
            const __m128 x = _mm_sub_ps(px, _mm_load_ps(four.x)), y = _mm_sub_ps(py, _mm_load_ps(four.y)),
                         z = _mm_sub_ps(pz, _mm_load_ps(four.z)), both = _mm_add_ps(reach, _mm_load_ps(four.radius));
            const __m128 away = _mm_add_ps(_mm_add_ps(_mm_mul_ps(x, x), _mm_mul_ps(y, y)), _mm_mul_ps(z, z));
            for (u32 near_ones = u32(_mm_movemask_ps(_mm_cmple_ps(away, _mm_mul_ps(both, both)))); near_ones;
                near_ones &= near_ones - 1)
                fn(at * 4 + u32(std::countr_zero(near_ones)));
        }
    }

    // The same for those that no plane of the view leaves outside.
    template <typename Fn>
    void seen(const CFrustum& view, Fn&& fn) const
    {
        __m128 planes[FRUSTUM_MAXPLANES][4];
        for (size_t i = 0; i < view.p_count; ++i)
        {
            const Fplane& plane = view.planes[i];
            planes[i][0] = _mm_set1_ps(plane.n.x);
            planes[i][1] = _mm_set1_ps(plane.n.y);
            planes[i][2] = _mm_set1_ps(plane.n.z);
            planes[i][3] = _mm_set1_ps(plane.d);
        }
        for (u32 at = 0; at < m_fours.size(); ++at)
        {
            const Four& four = m_fours[at];
            const u32 there = (1u << std::min(m_count - at * 4, 4u)) - 1;
            __m128 outside = _mm_setzero_ps();
            for (size_t i = 0; i < view.p_count; ++i)
            {
                const __m128 along = _mm_add_ps(_mm_mul_ps(planes[i][0], _mm_load_ps(four.x)),
                    _mm_mul_ps(planes[i][1], _mm_load_ps(four.y)));
                const __m128 distance =
                    _mm_add_ps(_mm_add_ps(along, _mm_mul_ps(planes[i][2], _mm_load_ps(four.z))), planes[i][3]);
                outside = _mm_or_ps(outside, _mm_cmpgt_ps(distance, _mm_load_ps(four.radius)));
            }
            for (u32 left = ~u32(_mm_movemask_ps(outside)) & there; left; left &= left - 1)
                fn(at * 4 + u32(std::countr_zero(left)));
        }
    }
};

// A portal seen from one of its two sectors.
struct PortalSide
{
    std::span<const Fvector> polygon; // convex
    Fvector normal;
    Fsphere bounds;
    u16 beyond; // the sector on the other side
};

// The convex polygon comes within r of p.
inline bool polygon_within(std::span<const Fvector> polygon, const Fvector& normal, const Fvector& p, float r)
{
    if (polygon.size() < 3 || _abs(normal.dotproduct(Fvector().sub(p, polygon[0]))) > r)
        return false;
    bool left = false, right = false;
    float nearest = flt_max;
    for (size_t i = 0; i < polygon.size(); ++i)
    {
        const Fvector& a = polygon[i];
        const Fvector edge = Fvector().sub(polygon[(i + 1) % polygon.size()], a);
        const Fvector to = Fvector().sub(p, a);
        const float side = normal.dotproduct(Fvector().crossproduct(edge, to));
        left |= side < 0.f;
        right |= side > 0.f;
        const float along = clampr(to.dotproduct(edge) / _max(edge.square_magnitude(), EPS_S), 0.f, 1.f);
        nearest = _min(nearest, Fvector().mad(to, edge, -along).square_magnitude());
    }
    // On one side of every edge it lies over the polygon, and the plane is near enough.
    return !(left && right) || nearest <= r * r;
}

// Where the way from -> to passes through the portal, 0 to 1 along it; flt_max when it does not.
inline float portal_crossed(const PortalSide& side, const Fvector& from, const Fvector& to)
{
    if (side.polygon.empty())
        return flt_max;
    const float before = side.normal.dotproduct(Fvector().sub(from, side.polygon[0]));
    const float after = side.normal.dotproduct(Fvector().sub(to, side.polygon[0]));
    if ((before < 0.f) == (after < 0.f))
        return flt_max;
    const float at = before / (before - after);
    return polygon_within(side.polygon, side.normal, Fvector().lerp(from, to, at), g_level_sectors->portal_frame) ? at : flt_max;
}

// The sector a way that began in `sector` ends in.
template <typename PortalsOf>
u16 sector_after(u16 sector, const Fvector& from, const Fvector& to, PortalsOf&& portals_of)
{
    constexpr u32 most = 8;
    float passed = -1.f;
    for (u32 portals = 0; portals < most; ++portals)
    {
        float nearest = flt_max;
        u16 next = sector;
        portals_of(sector, [&](const PortalSide& side) {
            const float at = portal_crossed(side, from, to);
            if (at > passed && at < nearest)
            {
                nearest = at;
                next = side.beyond;
            }
        });
        if (nearest == flt_max)
            break;
        passed = nearest;
        sector = next;
    }
    return sector;
}

// Adds the sectors behind every portal the sphere reaches, and behind theirs.
template <typename PortalsOf>
void flood_sectors(SectorSet& sectors, const Fsphere& sphere, PortalsOf&& portals_of)
{
    for (u32 i = 0; i < sectors.size() && !sectors.everywhere(); ++i)
    {
        portals_of(sectors[i], [&](const PortalSide& side) {
            if (!sectors.holds(side.beyond) &&
                sphere.P.distance_to_sqr(side.bounds.P) <= _sqr(sphere.R + side.bounds.R) &&
                polygon_within(side.polygon, side.normal, sphere.P, sphere.R))
                sectors.add(side.beyond);
        });
    }
}
} // namespace xray::render
