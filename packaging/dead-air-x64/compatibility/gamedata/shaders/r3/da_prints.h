#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Prints in soft ground as the terrain shows them (docs/dead-air/SNOW.md, "Prints in soft ground"): deffer_impl_flat.ps and
// da_voxel.ps take the relief, da_puddle_refl.ps and rain_patch_normal.ps the water in it. No geometry: the prints are a
// few centimetres deep. A frame without prints costs a comparison.
#ifndef DA_PRINTS_H
#define DA_PRINTS_H

#include "da_wetness.h"

// Round the camera, wrapped: height, slopes along world x and z, how far the ground round a point stands over it
// (da_prints_composite.cs). The caps are in da_prints_look.
Texture2D<float4> s_da_prints;

// x 1 / the side of the map (m), 0 = there are no prints; y how far it is shown (m), z 1 / the fade before that; w how far
// the prints shift the ground's texture (m)
static const float4 da_prints_xf = da_frame.da_prints_xf;
// x the height's cap (m), y the slopes'; z how deep under the ground water stands in the prints (m), w how much of it there
// is, 0..1
static const float4 da_prints_look = da_frame.da_prints_look;

float da_prints_shown(float3 pos_w)
{
	const float2 d = abs(pos_w.xz - eye_position.xz);
	return saturate((da_prints_xf.y - max(d.x, d.y)) * da_prints_xf.z);
}

// The water in a print, for da_puddles(): every pass that draws a puddle asks it here, by the place alone.
float da_print_water(float3 pos_w)
{
	const float shown = da_prints_shown(pos_w) * da_prints_look.w;
	[branch] if (shown <= 0.001)
		return 0.0;
	const float depth = -da_prints_look.x * s_da_prints.SampleLevel(smp_rtlinear, frac(pos_w.xz * da_prints_xf.x), 0).x;
	return smoothstep(da_prints_look.z, da_prints_look.z + 0.012, depth) * shown;
}

struct da_print
{
	float	pressed;	// 0..1: how much of a print's floor the ground is
	float	hollow;		// 0..1: how much of the sky its walls take
	float	water;		// 0..1
	float2	slope;		// metres a metre along world x and z
	float2	shift;		// m along them, from this point of the level's surface to the one the eye sees in the print
	bool	there;
};

// N_w: the normal of the level's surface there; share: how much of that surface the prints lie on.
da_print da_print_at(float3 pos_w, float3 N_w, float share)
{
	da_print P = (da_print)0;
	const float2 uv = pos_w.xz * da_prints_xf.x, gx = ddx(uv), gy = ddy(uv);
	const float shown = da_prints_shown(pos_w) * saturate((N_w.y - 0.5) * 4.0) * share;
	[branch] if (shown <= 0.001)
		return P;

	float4 at = s_da_prints.SampleGrad(smp_base, uv, gx, gy);
	// Near the eye the ray goes on under the surface to the print's floor. Two steps: the walls are low and the maps smooth.
	const float3 ray = pos_w - eye_position;
	const float far = length(ray);
	const float near_by = saturate(4.0 - 4.0 * far / max(da_prints_xf.w, 0.001));
	[branch] if (at.x * near_by < -0.01)
	{
		const float2 run = ray.xz * (N_w.y / max(-dot(N_w, ray), 0.25 * far)) * (da_prints_look.x * near_by);
		const float first = -at.x;
		at = s_da_prints.SampleGrad(smp_base, uv + run * (first * da_prints_xf.x), gx, gy);
		P.shift = run * (0.5 * (first + max(-at.x, 0.0)));
		at = s_da_prints.SampleGrad(smp_base, uv + P.shift * da_prints_xf.x, gx, gy);
	}
	P.there = any(at != 0.0);
	P.water = da_print_water(pos_w);
	P.pressed = smoothstep(0.001, 0.012, -at.x * da_prints_look.x) * shown;
	P.hollow = saturate(at.w) * shown;
	P.slope = at.yz * (da_prints_look.y * shown * (1.0 - P.water)); // the water is level
	return P;
}

// The shift as the ground's own texture coordinates have it: the surface is flat over a quad.
float2 da_print_shift_uv(da_print P, float3 pos_v, float2 uv, float3x3 v2w)
{
	const float2 wx = mul(v2w, ddx(pos_v)).xz, wy = mul(v2w, ddy(pos_v)).xz;
	const float2 ux = ddx(uv), uy = ddy(uv);
	const float det = wx.x * wy.y - wx.y * wy.x;
	const float2 k = float2(P.shift.x * wy.y - P.shift.y * wy.x, wx.x * P.shift.y - wx.y * P.shift.x);
	return abs(det) > 1e-12 ? (ux * k.x + uy * k.y) / det : float2(0.0, 0.0);
}

// The normal of the ground with its print: the pebbles and the straw are pressed flat into the surface's own (`ground`), and
// the print's slopes tilt it. In any space, all three in the same.
float3 da_print_normal(da_print P, float3 N, float3 ground, float3 slope)
{
	return normalize(lerp(normalize(N), ground, 0.5 * P.pressed) - slope);
}

// Packed ground is a little darker, and holds more of the rain; the walls keep the sky from it.
float3 da_print_albedo(da_print P, float3 D, float damp)
{
	D *= 1.0 - 0.12 * P.pressed - 0.2 * P.hollow;
	return lerp(D, da_saunderson(D), 0.6 * P.pressed * damp);
}

float da_print_gloss(da_print P, float G, float damp_gloss)
{
	return max(G, 1.5 * P.pressed * damp_gloss);
}

float da_print_sky(da_print P)
{
	return 1.0 - 0.5 * P.hollow;
}

#endif // DA_PRINTS_H
