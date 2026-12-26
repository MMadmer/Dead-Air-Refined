#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Sorting the effects' particles: how often each digit is found in a part.
#include "da_effect_sort.h"

ByteAddressBuffer keys : register(t0);
RWByteAddressBuffer counts : register(u0);

groupshared uint found[SORT_DIGITS];

[numthreads(SORT_LANES, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
	found[lane] = 0;
	found[lane + SORT_LANES] = 0;
	GroupMemoryBarrierWithGroupSync();
	for (uint i = 0; i < SORT_EACH; ++i)
	{
		const uint at = group.x * SORT_PART + i * SORT_LANES + lane;
		if (at < sort_keys)
			InterlockedAdd(found[digit_of(keys.Load(at * 8))], 1);
	}
	GroupMemoryBarrierWithGroupSync();
	counts.Store(count_place(lane, group.x), found[lane]);
	counts.Store(count_place(lane + SORT_LANES, group.x), found[lane + SORT_LANES]);
}
