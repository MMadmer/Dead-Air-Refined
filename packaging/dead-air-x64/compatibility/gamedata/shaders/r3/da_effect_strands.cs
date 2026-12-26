#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Each point of a ribbon writes the quads between it and the next one.
#include "da_effect_ribbons.h"
#include "da_effect_strands.h"

StructuredBuffer<EffectDraw> draws : register(t0);
ByteAddressBuffer records : register(t1);
ByteAddressBuffer keys : register(t2);
ByteAddressBuffer papers : register(t3);
ByteAddressBuffer sums : register(t4);

RibbonPoint point_at(uint i) { return records.Load<RibbonPoint>(keys.Load(i * 8 + 4) * 64); }

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
	const uint i = (strand_first + group.x) * 64 + lane;
	if (i + 1 >= strand_points || keys.Load(i * 8 + 12) == ~0u)
		return;
	const uint3 own = sums.Load3(sums_at(i)), next = sums.Load3(sums_at(i + 1));
	const uint count = next.x - own.x;
	if (!count)
		return;
	RibbonPoint a = point_at(i), b = point_at(i + 1);
	const Strands of = strands_of(papers, a.draw);
	const uint2 ends_of = sums.Load2(begin_at(own.z - 1));	// the first of the ribbon and the first of the next one
	const uint mapped = of.shape >> 1;
	if (mapped != 2)
	{
		const uint start = sums.Load(sums_at(ends_of.x) + 4), whole = sums.Load(sums_at(ends_of.y - 1) + 4) - start;
		const float scale = mapped == 0 ? of.tiles / max(whole, 1u) : of.tiles / 4096;
		a.along = (own.y - start) * scale;
		b.along = (next.y - start) * scale;
	}
	const bool begins = i == ends_of.x, ends = i + 2 == ends_of.y;
	const float3 before = begins ? a.pos : point_at(i - 1).pos, after = ends ? b.pos : point_at(i + 2).pos;
	const uint place = own.x - sums.Load(range_at(a.draw));
	const float3 eye = eye_of(papers).position;
	const EffectDraw e = draws[a.draw];
	for (uint k = 0; k < count && place + k < of.room; ++k)
	{
		const RibbonQuad q = { k / of.turns, count / of.turns, k % of.turns, of.turns, bool(of.shape & 1) };
		write_ribbon_quad(a, b, before, begins, after, ends, q, e, eye, of.vertices + place + k);
	}
}
