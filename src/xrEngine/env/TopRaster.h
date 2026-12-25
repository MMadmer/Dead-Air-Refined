// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Triangles seen from straight above, over a grid of square texels: what the maps of a level's topmost surfaces are made
// with (the openness to the sky and the wind, the snow's bake). A grid says how many texels it has (nx, nz), where a place
// of the world falls among them (fx, fz: whole numbers are the centres) and where a texel is kept (at).
#pragma once

#include "xrCore/_vector3d.h"

#include <algorithm>

#include <xmmintrin.h>

namespace env
{
// Three numbers side by side, one of each corner or of each edge; the fourth is nothing's.
inline __m128 raster_three(float a, float b, float c) { return _mm_setr_ps(a, b, c, 0.f); }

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
    // The weights of the three corners at once.
    const __m128 from_x = raster_three(bx, cx, ax), from_z = raster_three(bz, cz, az);
    const __m128 along_x = _mm_sub_ps(raster_three(cx, ax, bx), from_x), along_z = _mm_sub_ps(raster_three(cz, az, bz), from_z);
    const __m128 heights = raster_three(va.y, vb.y, vc.y), area = _mm_set1_ps(area2);
    for (int z = z0; z <= z1; ++z)
    {
        const __m128 row = _mm_mul_ps(along_x, _mm_sub_ps(_mm_set1_ps(float(z)), from_z));
        for (int x = x0; x <= x1; ++x)
        {
            const __m128 weights = _mm_sub_ps(row, _mm_mul_ps(_mm_sub_ps(_mm_set1_ps(float(x)), from_x), along_z));
            if (_mm_movemask_ps(_mm_cmplt_ps(_mm_mul_ps(weights, area), _mm_setzero_ps())) & 7)
                continue;
            const __m128 y = _mm_mul_ps(weights, heights);
            const __m128 sum = _mm_add_ss(_mm_add_ss(y, _mm_shuffle_ps(y, y, 1)), _mm_movehl_ps(y, y));
            write(g.at(x, z), clampr(_mm_cvtss_f32(sum) * inv, ylo, yhi));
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
    // The normals of the three edges at once, and what the triangle takes along each.
    const __m128 nx = raster_three(pz[0] - pz[1], pz[1] - pz[2], pz[2] - pz[0]);
    const __m128 nz = raster_three(px[1] - px[0], px[2] - px[1], px[0] - px[2]);
    __m128 lo = _mm_set1_ps(flt_max), hi = _mm_set1_ps(-flt_max);
    for (int k = 0; k < 3; ++k)
    {
        const __m128 d = _mm_add_ps(_mm_mul_ps(nx, _mm_set1_ps(px[k])), _mm_mul_ps(nz, _mm_set1_ps(pz[k])));
        lo = _mm_min_ps(lo, d);
        hi = _mm_max_ps(hi, d);
    }
    const __m128 sign = _mm_set1_ps(-0.f);
    const __m128 r = _mm_mul_ps(_mm_set1_ps(0.5f), _mm_add_ps(_mm_andnot_ps(sign, nx), _mm_andnot_ps(sign, nz)));
    for (int z = z0; z <= z1; ++z)
    {
        const __m128 row = _mm_mul_ps(nz, _mm_set1_ps(float(z)));
        for (int x = x0; x <= x1; ++x)
        {
            const __m128 c = _mm_add_ps(_mm_mul_ps(nx, _mm_set1_ps(float(x))), row);
            const __m128 overlap = _mm_and_ps(_mm_cmpge_ps(_mm_add_ps(c, r), lo), _mm_cmple_ps(_mm_sub_ps(c, r), hi));
            if ((_mm_movemask_ps(overlap) & 7) == 7)
                write(g.at(x, z));
        }
    }
}
} // namespace env
