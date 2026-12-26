#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sums over all points before: of the quads without the point's own, of the way and of the ribbons with it. The first
// point of a ribbon puts itself down as its beginning, the first and the last of a renderer where its quads are.
#include "da_effect_strands.h"

ByteAddressBuffer keys : register(t0);
RWByteAddressBuffer sums : register(u0);

groupshared uint all_quads, all_way, all_begin;
groupshared uint3 of_lanes[STRAND_LANES];

[numthreads(STRAND_LANES, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
	if (lane == 0)
		all_quads = all_way = all_begin = 0;
	GroupMemoryBarrierWithGroupSync();
	uint3 before = 0;
	for (uint block = lane; block < group.x; block += STRAND_LANES)
		before += sums.Load3(block_at(block));
	InterlockedAdd(all_quads, before.x);
	InterlockedAdd(all_way, before.y);
	InterlockedAdd(all_begin, before.z);

	const uint first = group.x * STRAND_BLOCK + lane * STRAND_EACH;
	uint3 its[STRAND_EACH];
	uint3 mine = 0;
	uint k;
	for (k = 0; k < STRAND_EACH; ++k)
	{
		its[k] = first + k < strand_points ? sums.Load3(sums_at(first + k)) : 0;
		mine += its[k];
	}
	of_lanes[lane] = mine;
	GroupMemoryBarrierWithGroupSync();
	uint3 running = uint3(all_quads, all_way, all_begin);
	for (uint other = 0; other < lane; ++other)
		running += of_lanes[other];
	for (k = 0; k < STRAND_EACH; ++k)
	{
		const uint i = first + k;
		if (i >= strand_points)
			break;
		const uint2 key = keys.Load2(i * 8);
		if (key.y == ~0u)
			break;
		running.yz += its[k].yz;
		sums.Store3(sums_at(i), running);
		const uint ribbon = running.z - 1, draw = key.x >> STRAND_NAME_BITS;
		const uint2 next = i + 1 < strand_points ? keys.Load2(i * 8 + 8) : ~0u;
		if (its[k].z)
			sums.Store(begin_at(ribbon), i);
		if (next.y == ~0u)
			sums.Store(begin_at(ribbon + 1), i + 1);
		if (i == 0 || keys.Load(i * 8 - 8) >> STRAND_NAME_BITS != draw)
			sums.Store(range_at(draw), running.x);
		if (next.y == ~0u || next.x >> STRAND_NAME_BITS != draw)
			sums.Store(range_at(draw) + 4, running.x);
		running.x += its[k].x;
	}
}
