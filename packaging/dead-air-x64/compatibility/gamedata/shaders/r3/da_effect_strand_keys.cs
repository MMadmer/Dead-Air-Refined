#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the points of ribbons are sorted by: first their order, then, once they are in it, their renderer and ribbon. The
// order among equals stays (da_effect_sort_move.cs).
#include "da_effect_strands.h"

ByteAddressBuffer records : register(t0);
ByteAddressBuffer seen : register(t1);
ByteAddressBuffer papers : register(t2);
RWByteAddressBuffer keys : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
	if (strand_blocks == 0)
	{
		// The groups: a renderer, which 64 of its records, their place among the keys.
		const uint2 entry = papers.Load2(32 + strand_draws * 32 + (strand_first + group.x) * 8);
		const Strands of = strands_of(papers, entry.x >> 18);
		const uint at = (entry.x & 0x3ffff) * 64 + lane;
		uint2 key = ~0u;
		if (at < seen.Load(of.counter * 4))
		{
			// Numbers below zero come first.
			const uint order = asuint(records.Load<RibbonPoint>((of.records + at) * 64).order);
			key = uint2(order >> 31 ? ~order : order | 0x80000000u, of.records + at);
		}
		keys.Store2((entry.y + lane) * 8, key);
		return;
	}
	const uint at = (strand_first + group.x) * 64 + lane;
	if (at >= strand_points)
		return;
	const uint record = keys.Load(at * 8 + 4);
	uint key = ~0u;
	if (record != ~0u)
	{
		const RibbonPoint p = records.Load<RibbonPoint>(record * 64);
		key = p.draw << STRAND_NAME_BITS | p.ribbon & (1u << STRAND_NAME_BITS) - 1;
	}
	keys.Store(at * 8, key);
}
