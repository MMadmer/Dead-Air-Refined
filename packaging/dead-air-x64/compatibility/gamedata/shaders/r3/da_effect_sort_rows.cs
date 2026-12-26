#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Sorting the effects' particles: a group for each digit adds up the counts of the parts before each one.
#include "da_effect_sort.h"

RWByteAddressBuffer counts : register(u0);

#define ROW 64
groupshared uint sums[ROW];

[numthreads(ROW, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
	uint before = 0;
	for (uint first = 0; first < sort_parts; first += ROW)
	{
		const uint part = first + lane;
		const uint mine = part < sort_parts ? counts.Load(count_place(group.x, part)) : 0;
		sums[lane] = mine;
		GroupMemoryBarrierWithGroupSync();
		for (uint level = 1; level < ROW; level <<= 1)
		{
			// The upper half of a block adds the last of the lower one.
			if (lane & level)
				sums[lane] += sums[(lane & ~(level * 2 - 1)) + level - 1];
			GroupMemoryBarrierWithGroupSync();
		}
		if (part < sort_parts)
			counts.Store(count_place(group.x, part), before + sums[lane] - mine);
		before += sums[ROW - 1];
		GroupMemoryBarrierWithGroupSync();
	}
	if (lane == 0)
		counts.Store(total_place(group.x), before);
}
