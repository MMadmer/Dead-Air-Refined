#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Wet ground closing over its prints (da_prints.cpp): the tiles of the fine map whose step has come, each by the time it
// waited. A print loses the same share of its depth in the same time, and its walls run into each other a little; what is
// too shallow to see is ground again. (A group may read a neighbour's border after that neighbour's own step: a step
// changes a depth by a hundredth.)

#include "da_prints_common.h"

struct da_pr_closing // prints::Closing
{
	uint tile;
	float left;	// the share of the depth that is left
	float run;	// the weight of the blur
	uint unused;
};
StructuredBuffer<da_pr_closing> s_pr_closings : register(t8);

RWTexture2D<uint> u_map : register(u0);

uniform float4 da_pr_map; // x texels per metre, y texels per side, zw first world texel of the window

#define SIDE 10u
groupshared float gs_depth[SIDE * SIDE];

float da_pr_at(int2 c, int x, int y)
{
	return gs_depth[uint(c.y + y) * SIDE + uint(c.x + x)];
}

[numthreads(8, 8, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
	const da_pr_closing C = s_pr_closings[gid.z];
	const int2 o = da_pr_tile(C.tile) + int2(gid.xy) * 8;
	const int n = int(da_pr_map.y);
	const int2 w0 = int2(da_pr_map.zw);
	[loop] for (uint k = gi; k < SIDE * SIDE; k += 64u)
	{
		const int2 t = o - 1 + int2(k % SIDE, k / SIDE);
		const bool inside = all(t >= w0) && all(t < w0 + n);
		gs_depth[k] = inside ? da_pr_depth(u_map[da_pr_wrap(t, n)]) : 0.0;
	}
	GroupMemoryBarrierWithGroupSync();

	const int2 c = int2(tid.xy) + 1;
	const float own = da_pr_at(c, 0, 0);
	const float beside = da_pr_at(c, -1, 0) + da_pr_at(c, 1, 0) + da_pr_at(c, 0, -1) + da_pr_at(c, 0, 1);
	const float across = da_pr_at(c, -1, -1) + da_pr_at(c, 1, -1) + da_pr_at(c, -1, 1) + da_pr_at(c, 1, 1);
	const float blurred = (4.0 * own + 2.0 * beside + across) * (1.0 / 16.0);
	const float d = lerp(own, blurred, C.run) * C.left;
	u_map[da_pr_wrap(o + int2(tid.xy), n)] = d > 0.0003 ? da_pr_word(d) : DA_PR_UNTOUCHED;
}
