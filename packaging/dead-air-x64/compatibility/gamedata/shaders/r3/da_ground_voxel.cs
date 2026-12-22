#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The voxel terrain in the near ground window (da_ground.cpp): after the collision mesh's raster of the same rectangle
// (da_ground_raster.cs), one thread a texel, the same heights in the same order - the highest the surface has over the
// texel's square in the solid map, its height at the centre in the low one where it is a floor.

#include "da_voxel_ground.h"

RWTexture2D<uint> u_solid : register(u0);
RWTexture2D<uint> u_low : register(u1);

uniform float4 da_gr_rect; // world texels x0, z0, x1, z1 (exclusive) being rebuilt
uniform float4 da_gr_win;  // x texel (m), z texels a side

// da_ground_raster.cs
uint da_ground_ord(float f)
{
	const uint u = asuint(f);
	return (u & 0x80000000u) ? ~u : (u | 0x80000000u);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	const int2 t = int2(da_gr_rect.xy) + int2(id.xy);
	[branch] if (t.x >= int(da_gr_rect.z) || t.y >= int(da_gr_rect.w))
		return;
	float y;
	float2 slope;
	[branch] if (!voxel_ground((float2(t) + 0.5) * da_gr_win.x, y, slope))
		return;
	const int n = int(da_gr_win.z);
	const int2 at = int2(uint2(t + n * 256) % uint(n));
	InterlockedMax(u_solid[at], da_ground_ord(y + (abs(slope.x) + abs(slope.y)) * da_gr_win.x * 0.5));
	[branch] if (dot(slope, slope) < 9.0)
		InterlockedMax(u_low[at], ~da_ground_ord(y));
}
