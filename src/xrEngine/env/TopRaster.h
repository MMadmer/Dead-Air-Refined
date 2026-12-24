// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Triangles seen from straight above, over a grid of square texels: what the maps of a level's topmost surfaces are made
// with (the openness to the sky and the wind, the snow's bake). A grid says how many texels it has (nx, nz), where a place
// of the world falls among them (fx, fz: whole numbers are the centres) and where a texel is kept (at).
#pragma once

#include "xrCore/_vector3d.h"

#include <algorithm>

namespace env
{
// Every texel CENTRE inside the triangle (XZ projection): write(index, y on the triangle's plane there).
template <typename Grid, typename Write>
void raster_centres(const Grid& g, const Fvector& va, const Fvector& vb, const Fvector& vc, const Write& write)
{
    const float ax = g.fx(va.x), az = g.fz(va.z);
    const float bx = g.fx(vb.x), bz = g.fz(vb.z);
    const float cx = g.fx(vc.x), cz = g.fz(vc.z);
    const float area2 = (bx - ax) * (cz - az) - (cx - ax) * (bz - az);
    if (_abs(area2) < 1e-6f)
        return;
    const float inv = 1.f / area2;
    const int x0 = std::max(iCeil(std::min({ax, bx, cx})), 0), x1 = std::min(iFloor(std::max({ax, bx, cx})), g.nx - 1);
    const int z0 = std::max(iCeil(std::min({az, bz, cz})), 0), z1 = std::min(iFloor(std::max({az, bz, cz})), g.nz - 1);
    const float ylo = std::min({va.y, vb.y, vc.y}), yhi = std::max({va.y, vb.y, vc.y});
    for (int z = z0; z <= z1; ++z)
    {
        const float pz = float(z);
        for (int x = x0; x <= x1; ++x)
        {
            const float px = float(x);
            const float wa = (cx - bx) * (pz - bz) - (px - bx) * (cz - bz);
            const float wb = (ax - cx) * (pz - cz) - (px - cx) * (az - cz);
            const float wc = (bx - ax) * (pz - az) - (px - ax) * (bz - az);
            if (wa * area2 < 0.f || wb * area2 < 0.f || wc * area2 < 0.f)
                continue;
            write(g.at(x, z), clampr((wa * va.y + wb * vb.y + wc * vc.y) * inv, ylo, yhi));
        }
    }
}

// Every texel the triangle's XZ projection touches at all (separating axes), slivers and walls
// included: write(index).
template <typename Grid, typename Write>
void raster_cover(const Grid& g, const Fvector& va, const Fvector& vb, const Fvector& vc, const Write& write)
{
    const float px[3] = {g.fx(va.x), g.fx(vb.x), g.fx(vc.x)};
    const float pz[3] = {g.fz(va.z), g.fz(vb.z), g.fz(vc.z)};
    const int x0 = std::max(iFloor(std::min({px[0], px[1], px[2]}) + 0.5f), 0);
    const int x1 = std::min(iFloor(std::max({px[0], px[1], px[2]}) + 0.5f), g.nx - 1);
    const int z0 = std::max(iFloor(std::min({pz[0], pz[1], pz[2]}) + 0.5f), 0);
    const int z1 = std::min(iFloor(std::max({pz[0], pz[1], pz[2]}) + 0.5f), g.nz - 1);
    if (x0 > x1 || z0 > z1)
        return;
    float nxs[3], nzs[3], lo[3], hi[3];
    for (int e = 0; e < 3; ++e)
    {
        const int f = (e + 1) % 3;
        nxs[e] = -(pz[f] - pz[e]);
        nzs[e] = px[f] - px[e];
        lo[e] = flt_max;
        hi[e] = -flt_max;
        for (int k = 0; k < 3; ++k)
        {
            const float d = nxs[e] * px[k] + nzs[e] * pz[k];
            lo[e] = std::min(lo[e], d);
            hi[e] = std::max(hi[e], d);
        }
    }
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x)
        {
            bool overlap = true;
            for (int e = 0; e < 3 && overlap; ++e)
            {
                const float c = nxs[e] * float(x) + nzs[e] * float(z);
                const float r = 0.5f * (_abs(nxs[e]) + _abs(nzs[e]));
                overlap = c + r >= lo[e] && c - r <= hi[e];
            }
            if (overlap)
                write(g.at(x, z));
        }
}
} // namespace env
