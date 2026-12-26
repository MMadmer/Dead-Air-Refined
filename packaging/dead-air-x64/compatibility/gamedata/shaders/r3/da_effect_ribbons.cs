#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ribbons of the effects (xrEffects/Play/Show.cpp lays them): each quad of one becomes four vertices of the kind the
// sprites have, on a curve through the points.
#include "da_effect_sprites.h"

struct RibbonPoint
{
	float3 pos;
	float width;
	uint2 color;			// halves
	uint2 material;
	uint2 facing;			// nothing when it is the eye it faces; the twist
	float along;
	uint ribbon;
	float order;
	uint draw;
	uint2 unused;
};

StructuredBuffer<EffectDraw> draws : register(t0);
StructuredBuffer<RibbonPoint> points : register(t1);
StructuredBuffer<uint2> quads : register(t2);	// RibbonQuad

uniform float4 da_effect_records;	// the quads, the first of them among the vertices
uniform float4 da_effect_eye;

struct Side
{
	float3 pos;
	float3 right;
	float3 up;
	float half_width;
	float4 color;
	float along;
};

float3 way_or(float3 v, float3 otherwise)
{
	const float size2 = dot(v, v);
	return size2 > 1e-12f ? v * rsqrt(size2) : otherwise;
}

Side side_at(RibbonPoint a, RibbonPoint b, float3 from, float3 to, float span, float t)
{
	const float t2 = t * t, t3 = t2 * t;
	Side s;
	s.pos = (2 * t3 - 3 * t2 + 1) * a.pos + span * (t3 - 2 * t2 + t) * from + span * (t3 - t2) * to + (3 * t2 - 2 * t3) * b.pos;
	const float3 ahead = way_or(lerp(from, to, t), from);
	const float4 turned = lerp(halves(a.facing), halves(b.facing), t);
	const float3 towards = dot(turned.xyz, turned.xyz) > 1e-6f ? normalize(turned.xyz) : way_or(da_effect_eye.xyz - s.pos, float3(0, 1, 0));
	const float3 right = way_or(cross(ahead, towards), float3(1, 0, 0)), up = cross(right, ahead);
	float sine, cosine;
	sincos(turned.w, sine, cosine);
	s.right = right * cosine + up * sine;
	s.up = up * cosine - right * sine;
	s.half_width = lerp(a.width, b.width, t) * 0.5f;
	s.color = lerp(halves(a.color), halves(b.color), t);
	s.along = lerp(a.along, b.along, t);
	return s;
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= (uint)da_effect_records.x)
		return;
	const uint2 quad = quads[id.x];
	const uint step = quad.y & 0xff, steps = quad.y >> 8 & 0xff;
	const bool begins = quad.y >> 16 & 1, ends = quad.y >> 17 & 1, tube = quad.y >> 28 & 1;
	const uint turn = quad.y >> 18 & 0x1f, turns = quad.y >> 23 & 0x1f;

	const RibbonPoint a = points[quad.x], b = points[quad.x + 1];
	const float span = distance(a.pos, b.pos);
	const float3 way = (b.pos - a.pos) / max(span, 1e-6f);
	const float3 way_before = begins ? way : way_or(a.pos - points[quad.x - 1].pos, way);
	const float3 way_after = ends ? way : way_or(points[quad.x + 2].pos - b.pos, way);
	float3 from = way_or(way_before + way, way), to = way_or(way + way_after, way);
	// The bend goes on to the ends.
	if (begins)
		from = 2 * dot(way, to) * way - to;
	if (ends)
		to = 2 * dot(way, from) * way - from;

	const EffectDraw e = draws[a.draw];
	const Side sides[2] = { side_at(a, b, from, to, span, float(step) / steps), side_at(a, b, from, to, span, float(step + 1) / steps) };
	const uint at = ((uint)da_effect_records.y + id.x) * 4 * vertex_size;
	const float around = 6.2831853f / turns;
	for (uint k = 0; k < 2; ++k)
	{
		const Side s = sides[k];
		const float wide = s.half_width * e.fade.z;
		float2 low = 0, high = 0;
		float v0 = 1, v1 = 0;
		if (tube)
		{
			sincos(turn * around, low.y, low.x);
			sincos((turn + 1) * around, high.y, high.x);
			v0 = 1 - float(turn) / turns;
			v1 = 1 - float(turn + 1) / turns;
		}
		else
		{
			sincos(turn * around * 0.5f, high.y, high.x);
			low = -high;
		}
		const float4 c = saturate(s.color * float4(e.fade.xxx, e.fade.y));
		const uint4 parts = (uint4)(c * 255.0f + 0.5f);
		const uint color = parts.w << 24 | parts.x << 16 | parts.y << 8 | parts.z;
		put(at + k * 2 * vertex_size, s.pos + (s.right * low.x + s.up * low.y) * wide, color, float2(s.along, v0), float3(0, 0, softness(e)));
		put(at + (k * 2 + 1) * vertex_size, s.pos + (s.right * high.x + s.up * high.y) * wide, color, float2(s.along, v1), float3(0, 0, softness(e)));
	}
}
