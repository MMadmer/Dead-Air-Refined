// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sectors a thing stands in, told from the portals alone: what its sphere reaches through, and what its way led
// through. A level's portals are given by portals_of(sector, visit), which visits each portal of a sector as a PortalSide.
#pragma once

#include "xrCDB/ISpatial.h"

#include <span>

namespace xray::render
{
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
    constexpr float frame = 0.05f; // a portal's edge lies in the wall
    return polygon_within(side.polygon, side.normal, Fvector().lerp(from, to, at), frame) ? at : flt_max;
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
