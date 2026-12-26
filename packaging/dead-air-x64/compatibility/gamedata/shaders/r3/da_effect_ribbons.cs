#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ribbons of the effects the processor lays (xrEffects/Play/Show.cpp).
#include "da_effect_ribbons.h"

StructuredBuffer<EffectDraw> draws : register(t0);
StructuredBuffer<RibbonPoint> points : register(t1);
StructuredBuffer<uint2> quads : register(t2);	// RibbonQuad (Show.h)

uniform float4 da_effect_records;	// the quads, the first of them among the vertices
uniform float4 da_effect_eye;

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= (uint)da_effect_records.x)
		return;
	const uint2 quad = quads[id.x];
	const bool begins = quad.y >> 16 & 1, ends = quad.y >> 17 & 1;
	const RibbonQuad q = { quad.y & 0xff, quad.y >> 8 & 0xff, quad.y >> 18 & 0x1f, quad.y >> 23 & 0x1f, bool(quad.y >> 28 & 1) };
	const RibbonPoint a = points[quad.x], b = points[quad.x + 1];
	const float3 before = begins ? a.pos : points[quad.x - 1].pos, after = ends ? b.pos : points[quad.x + 2].pos;
	write_ribbon_quad(a, b, before, begins, after, ends, q, draws[a.draw], da_effect_eye.xyz, (uint)da_effect_records.y + id.x);
}
