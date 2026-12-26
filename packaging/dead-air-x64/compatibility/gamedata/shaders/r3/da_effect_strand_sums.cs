#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Of each point of a ribbon: the quads to the next one, the way from the one before it and whether a ribbon begins with it.
// Then of each block of points the sum of them.
#include "da_effect_strands.h"

ByteAddressBuffer records : register(t0);
ByteAddressBuffer keys : register(t1);
ByteAddressBuffer papers : register(t2);
RWByteAddressBuffer sums : register(u0);

groupshared uint all_quads, all_way, all_begin;

RibbonPoint point_at(uint i, out bool there)
{
	const uint record = i < strand_points ? keys.Load(i * 8 + 4) : ~0u;
	there = record != ~0u;
	return records.Load<RibbonPoint>((there ? record : 0) * 64);
}
bool is_one(RibbonPoint a, RibbonPoint b) { return a.draw == b.draw && a.ribbon == b.ribbon; }

float bend(float3 way, float length_of, float3 other)
{
	const float size = length(other) * length_of;
	return size > 1e-12f ? acos(clamp(dot(way, other) / size, -1.0f, 1.0f)) : 0;
}

// More where a ribbon bends in the picture, none where it is behind the camera (lay_ribbons of Show.cpp).
uint quads_of(uint i, RibbonPoint a, RibbonPoint b, RibbonPoint before, bool has_before)
{
	const Strands of = strands_of(papers, a.draw);
	const StrandEye eye = eye_of(papers);
	const float3 way = b.pos - a.pos;
	const float size = length(way), depth = max(dot(eye.forward, a.pos - eye.position), dot(eye.forward, b.pos - eye.position));
	if (size < 1e-6f || depth <= 0)
		return 0;
	uint steps = of.steps;
	if (!steps)
	{
		bool has_after;
		const RibbonPoint after = point_at(i + 2, has_after);
		has_after = has_after && is_one(b, after);
		const float angle = max(has_before ? bend(way, size, a.pos - before.pos) : 0, has_after ? bend(way, size, after.pos - b.pos) : 0);
		steps = clamp((uint)ceil(sqrt(angle * size * eye.size_at_one / max(depth, 0.1f) * 60)), 1u, STRAND_MOST_STEPS);
	}
	return steps * of.turns;
}

[numthreads(STRAND_LANES, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
	if (lane == 0)
		all_quads = all_way = all_begin = 0;
	GroupMemoryBarrierWithGroupSync();
	uint3 mine = 0;
	for (uint k = 0; k < STRAND_EACH; ++k)
	{
		const uint i = group.x * STRAND_BLOCK + lane * STRAND_EACH + k;
		if (i >= strand_points)
			break;
		bool there, has_before = false, has_next;
		const RibbonPoint a = point_at(i, there);
		uint3 its = 0;
		if (there)
		{
			const RibbonPoint before = point_at(i ? i - 1 : i, has_before), next = point_at(i + 1, has_next);
			has_before = i && is_one(before, a);
			has_next = has_next && is_one(a, next);
			// Whole parts of a metre: differences of their sums are right however many there are.
			its = uint3(has_next ? quads_of(i, a, next, before, has_before) : 0, has_before ? (uint)(distance(before.pos, a.pos) * 4096 + 0.5f) : 0, !has_before);
		}
		sums.Store3(sums_at(i), its);
		mine += its;
	}
	InterlockedAdd(all_quads, mine.x);
	InterlockedAdd(all_way, mine.y);
	InterlockedAdd(all_begin, mine.z);
	GroupMemoryBarrierWithGroupSync();
	if (lane == 0)
		sums.Store3(block_at(group.x), uint3(all_quads, all_way, all_begin));
}
