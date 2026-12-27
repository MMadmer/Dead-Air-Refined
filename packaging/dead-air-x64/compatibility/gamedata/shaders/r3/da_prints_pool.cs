#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The fine map of prints handed down to the coarse one where it changed (da_prints.cpp): one group per tile of 64 fine
// texels, one thread per coarse texel, which keeps the mean depth of its 8 x 8 - the volume that was pressed out.

#include "da_prints_common.h"

Texture2D<uint> s_da_pr_l0;
StructuredBuffer<uint> s_pr_tiles : register(t8);

RWTexture2D<uint> u_map : register(u0);

uniform float4 da_pr_map;  // the fine map: x texels per metre, y texels per side, zw first world texel of the window
uniform float4 da_pr_map1; // the coarse one

[numthreads(8, 8, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
	const int2 b0 = da_pr_tile(s_pr_tiles[gid.x]) + int2(tid.xy) * 8;
	const int2 t1 = b0 / 8; // (whole eights, below zero too)
	const int n0 = int(da_pr_map.y), n1 = int(da_pr_map1.y);
	const int2 w0 = int2(da_pr_map.zw), w1 = int2(da_pr_map1.zw);
	[branch] if (any(b0 < w0) || any(b0 + 8 > w0 + n0) || any(t1 < w1) || any(t1 >= w1 + n1))
		return;

	float sum = 0.0;
	[loop] for (int j = 0; j < 8; ++j)
	{
		[unroll] for (int i = 0; i < 8; ++i)
			sum += da_pr_depth(s_da_pr_l0.Load(int3(da_pr_wrap(b0 + int2(i, j), n0), 0)));
	}
	u_map[da_pr_wrap(t1, n1)] = sum > 0.0 ? da_pr_word(sum * (1.0 / 64.0)) : DA_PR_UNTOUCHED;
}
