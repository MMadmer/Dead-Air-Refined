#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which lamps show (Render/LampVisibility.cpp; docs/dead-air/LIGHT_VOLUMES.md, "Lamps out of sight"). A lamp's rectangle of
// the screen is walked down the frame's depth pyramid: a texel whose farthest pixel lies before the lamp's volume hides
// that part of it, any other is looked into, down to the pixels. One pixel of the world behind the place where the volume
// begins and the lamp shows; the sky counts for a lamp that lights the air before it.
#define DA_HZB_SLOT t1
#include "da_hzb.h"

struct Lamp
{
	uint	first, last;	// the rectangle's pixels, y in the high half
	float	nearest;		// the view depth the volume begins at
	uint	air;
	float4	ball;			// the sphere round the volume, in view space
};

StructuredBuffer<Lamp>	da_lamps	: register(t0);
Texture2D	s_depth_copy;
RWByteAddressBuffer	da_lamps_seen	: register(u0);
uniform float4	da_lamp_seen;	// x the lamps

// Four children a level of the pyramid at most, one of them open.
#define STACK	48
// A lamp this long undecided shows.
#define STEPS	512

int2	unpack_pixel	(uint v)	{ return int2(v & 0xffff, v >> 16); }
uint	pack_texel	(uint level, int2 t)	{ return level << 28 | uint(t.y) << 14 | uint(t.x); }

// The depth the ball begins at under a square of the screen (pixels: its middle, half its side), never more than the
// truth; 0 where the square misses it. The square's rays lie within `spread` radians of the middle one, and a ball turned
// about the eye by so much stays in one larger by its distance times it.
float	ball_begins	(float4 ball, float2 middle, float side)
{
	const float2 step = 2.0f / (da_hzb.zw * da_hzb_proj.xy);
	const float2 ndc = float2(middle.x / da_hzb.z * 2.0f - 1.0f, 1.0f - middle.y / da_hzb.w * 2.0f);
	const float3 ray = normalize(float3((ndc - da_hzb_proj2.xy) / da_hzb_proj.xy, 1.0f));
	const float spread = length(step) * side;
	const float away = length(ball.xyz);
	const float r = ball.w + (away + ball.w) * spread;
	const float along = dot(ray, ball.xyz);
	const float inside = along * along - away * away + r * r;
	if (inside < 0.0f)
		return 0.0f;
	return max(max(along - sqrt(inside), 0.0f) * max(ray.z - spread, 0.0f), 0.0001f);
}

[numthreads(8, 1, 1)]
void main(uint id : SV_DispatchThreadID)
{
	if (id >= uint(da_lamp_seen.x))
		return;
	const Lamp lamp = da_lamps[id];
	const int2 p0 = unpack_pixel(lamp.first), p1 = unpack_pixel(lamp.last);

	uint stack[STACK];
	uint top = 0;
	// From the level where the rectangle spans two texels at most.
	{
		const uint span = uint(max(p1.x - p0.x, p1.y - p0.y));
		const uint k = min(span > 0u ? firstbithigh(span) : 0u, uint(da_hzb.y) - 1u);
		const int2 a = p0 >> int(k + 1u), b = p1 >> int(k + 1u);
		for (int y = a.y; y <= b.y; ++y)
			for (int x = a.x; x <= b.x; ++x)
				if (top < STACK)
					stack[top++] = pack_texel(k, int2(x, y));
	}

	uint seen = 0;
	uint steps = 0;
	[loop] while (top > 0 && seen == 0)
	{
		if (++steps > STEPS)
		{
			seen = 1;
			break;
		}
		const uint cell = stack[--top];
		const uint k = cell >> 28;
		const int2 t = int2(cell & 0x3fff, (cell >> 14) & 0x3fff);
		const float side = float(1u << k); // half of the texel's, in pixels
		const float begins = ball_begins(lamp.ball, (float2(t) * 2.0f + 1.0f) * side, side);
		if (begins <= 0.0f)
			continue;
		const float depth = da_hzb_proj.z + da_hzb_proj.w / max(begins, lamp.nearest);
		const float deepest = da_hzb_tex.Load(int3(int2(da_hzb_lv[k].xy) + t, 0));
		if (depth > deepest)
			continue;
		if (k > 0)
		{
			const int2 last = int2(da_hzb_lv[k - 1].zw) - 1;
			const int2 a = max(t * 2, p0 >> int(k)), b = min(min(t * 2 + 1, p1 >> int(k)), last);
			for (int y = a.y; y <= b.y; ++y)
				for (int x = a.x; x <= b.x; ++x)
					if (top < STACK)
						stack[top++] = pack_texel(k - 1, int2(x, y));
			continue;
		}
		if (deepest < 1.0f || lamp.air != 0)
		{
			seen = 1;
			break;
		}
		// The sky and something before it.
		for (int i = 0; i < 4; ++i)
		{
			const int2 p = min(t * 2 + int2(i & 1, i >> 1), int2(da_hzb.zw) - 1);
			const float d = s_depth_copy.Load(int3(p, 0)).x;
			if (d < 1.0f && d >= depth)
				seen = 1;
		}
	}
	da_lamps_seen.Store(id * 4, seen);
}
