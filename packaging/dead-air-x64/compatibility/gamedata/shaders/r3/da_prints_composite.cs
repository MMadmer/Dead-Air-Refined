#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the terrain's shaders read of the prints ($user$da_prints, da_prints.h), over a list of tiles of 64 texels: the
// height with the low rim the pressed ground raises round a print, its slopes, and how far the ground round a point stands
// over it.

#include "da_prints_common.h"

Texture2D<uint> s_da_pr_l0;
StructuredBuffer<uint> s_pr_tiles : register(t8);

RWTexture2D<snorm float4> u_ground : register(u0);

uniform float4 da_pr_map; // x texels per metre, y texels per side, zw first world texel of the window

#define DEEP 14u	// the group's 8 texels, one round them for the slopes and two more for the rim's
#define HIGH 10u
groupshared float gs_depth[DEEP * DEEP];
groupshared float2 gs_ground[HIGH * HIGH]; // height, hollow

[numthreads(8, 8, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
	const int2 o = da_pr_tile(s_pr_tiles[gid.z]) + int2(gid.xy) * 8;
	const int n = int(da_pr_map.y);
	const int2 w0 = int2(da_pr_map.zw);
	[loop] for (uint k = gi; k < DEEP * DEEP; k += 64u)
	{
		const int2 t = o - 3 + int2(k % DEEP, k / DEEP);
		const bool inside = all(t >= w0) && all(t < w0 + n);
		gs_depth[k] = inside ? da_pr_depth(s_da_pr_l0.Load(int3(da_pr_wrap(t, n), 0))) : 0.0;
	}
	GroupMemoryBarrierWithGroupSync();

	[loop] for (uint h = gi; h < HIGH * HIGH; h += 64u)
	{
		const uint2 c = uint2(h % HIGH, h / HIGH) + 2u;
		float mean = 0.0;
		[unroll] for (uint j = 0; j < 5u; ++j)
		{
			[unroll] for (uint i = 0; i < 5u; ++i)
				mean += gs_depth[(c.y - 2u + j) * DEEP + c.x - 2u + i];
		}
		mean *= 1.0 / 25.0;
		const float d = gs_depth[c.y * DEEP + c.x];
		gs_ground[h] = float2(min(0.5 * max(mean - d, 0.0), 0.015) - d, saturate((d - mean) * 50.0));
	}
	GroupMemoryBarrierWithGroupSync();

	const uint at = (tid.y + 1u) * HIGH + tid.x + 1u;
	const float2 slope = float2(gs_ground[at + 1u].x - gs_ground[at - 1u].x, gs_ground[at + HIGH].x - gs_ground[at - HIGH].x)
		* (0.5 * da_pr_map.x);
	u_ground[da_pr_wrap(o + int2(tid.xy), n)] = float4(gs_ground[at].x / DA_PR_CAP, slope / DA_PR_SLOPE, gs_ground[at].y);
}
