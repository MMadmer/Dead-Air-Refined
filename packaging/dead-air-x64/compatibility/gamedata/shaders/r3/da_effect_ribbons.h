#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A quad of a ribbon of an effect: four vertices of the kind the sprites have, on a curve through the ribbon's points.
#ifndef DA_EFFECT_RIBBONS_H
#define DA_EFFECT_RIBBONS_H

#include "da_effect_sprites.h"
#include "da_effect_ribbon_point.h"

struct RibbonQuad
{
	uint step, steps;		// along the curve between two points
	uint turn, turns;		// round its middle
	bool tube;				// the strips lie on a circle, else all go through the middle
};

struct RibbonSide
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

RibbonSide side_at(RibbonPoint a, RibbonPoint b, float3 from, float3 to, float span, float t, float3 eye)
{
	const float t2 = t * t, t3 = t2 * t;
	RibbonSide s;
	s.pos = (2 * t3 - 3 * t2 + 1) * a.pos + span * (t3 - 2 * t2 + t) * from + span * (t3 - t2) * to + (3 * t2 - 2 * t3) * b.pos;
	const float3 ahead = way_or(lerp(from, to, t), from);
	const float4 turned = lerp(halves(a.facing), halves(b.facing), t);
	const float3 towards = dot(turned.xyz, turned.xyz) > 1e-6f ? normalize(turned.xyz) : way_or(eye - s.pos, float3(0, 1, 0));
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

// Between the points `a` and `b`; the one before them and the one after them bend the curve where they are.
void write_ribbon_quad(RibbonPoint a, RibbonPoint b, float3 before, bool begins, float3 after, bool ends, RibbonQuad q, EffectDraw e, float3 eye, uint place)
{
	const float span = distance(a.pos, b.pos);
	const float3 way = (b.pos - a.pos) / max(span, 1e-6f);
	const float3 way_before = begins ? way : way_or(a.pos - before, way);
	const float3 way_after = ends ? way : way_or(after - b.pos, way);
	float3 from = way_or(way_before + way, way), to = way_or(way + way_after, way);
	// The bend goes on to the ends.
	if (begins)
		from = 2 * dot(way, to) * way - to;
	if (ends)
		to = 2 * dot(way, from) * way - from;

	const RibbonSide sides[2] = { side_at(a, b, from, to, span, float(q.step) / q.steps, eye), side_at(a, b, from, to, span, float(q.step + 1) / q.steps, eye) };
	const uint at = place * 4 * vertex_size;
	const float around = 6.2831853f / q.turns;
	for (uint k = 0; k < 2; ++k)
	{
		const RibbonSide s = sides[k];
		const float wide = s.half_width * e.fade.z;
		float2 low = 0, high = 0;
		float v0 = 1, v1 = 0;
		if (q.tube)
		{
			sincos(q.turn * around, low.y, low.x);
			sincos((q.turn + 1) * around, high.y, high.x);
			v0 = 1 - float(q.turn) / q.turns;
			v1 = 1 - float(q.turn + 1) / q.turns;
		}
		else
		{
			sincos(q.turn * around * 0.5f, high.y, high.x);
			low = -high;
		}
		const float4 c = saturate(s.color * float4(e.fade.xxx, e.fade.y));
		const uint4 parts = (uint4)(c * 255.0f + 0.5f);
		const uint color = parts.w << 24 | parts.x << 16 | parts.y << 8 | parts.z;
		put(at + k * 2 * vertex_size, s.pos + (s.right * low.x + s.up * low.y) * wide, color, float2(s.along, v0), float3(0, 0, softness(e)));
		put(at + (k * 2 + 1) * vertex_size, s.pos + (s.right * high.x + s.up * high.y) * wide, color, float2(s.along, v1), float3(0, 0, softness(e)));
	}
}

#endif
