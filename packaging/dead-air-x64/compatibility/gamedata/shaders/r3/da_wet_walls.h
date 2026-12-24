#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rain at the walls, in the full-screen wet pass (rain_patch_normal.ps): the streaks a wall takes the water in, the
// damp that climbs from the ground at its foot, and the line a roof's edge drips on the ground. All three read the
// frame's rain map, the world's depth from straight above: no texture and no pass of their own. After shadow.h, whose
// s_smap is the rain map here, and da_wetness.h.
#ifndef DA_WET_WALLS_H
#define DA_WET_WALLS_H

#include "shared\frame_constants.h"

// x = the water at the walls on (r__wet_detail 2, cl_da_wet_look).
static const float4 da_wet_look = da_frame.da_wet_look;

// A direction of the ground plane from the geometric normal, in steps of a sixteenth of a turn. A coordinate along a
// wall is a product with positions hundreds of metres long: off the axis of every bump of the normal map it was a
// different place on the wall for every pixel.
float2 da_wall_axis(float3 geo_w)
{
	const float a = round(atan2(geo_w.z, geo_w.x) * 2.5464791f) * 0.39269908f;
	return float2(-sin(a), cos(a));
}

float da_wall_hash(float3 g)
{
	g = frac(g * float3(0.1271f, 0.2473f, 0.3117f) + float3(0.71f, 0.13f, 0.37f));
	g += dot(g, g.zyx + 31.73f);
	return frac((g.x + g.y) * g.z);
}

// Value noise over the world, narrow across and long down when its argument is scaled so.
float da_wall_noise(float3 p)
{
	const float3 g = floor(p);
	float3 f = p - g;
	f = f * f * (3.0f - 2.0f * f);
	const float4 lo = float4(da_wall_hash(g), da_wall_hash(g + float3(1, 0, 0)),
		da_wall_hash(g + float3(0, 0, 1)), da_wall_hash(g + float3(1, 0, 1)));
	const float4 hi = float4(da_wall_hash(g + float3(0, 1, 0)), da_wall_hash(g + float3(1, 1, 0)),
		da_wall_hash(g + float3(0, 1, 1)), da_wall_hash(g + float3(1, 1, 1)));
	const float4 m = lerp(lo, hi, f.y);
	const float2 r = lerp(m.xz, m.yw, f.x);
	return lerp(r.x, r.y, f.z);
}

// The share of the wall's water at this place, 0.35 to 1: streaks some fifteen centimetres wide and a metre and more
// long, few on a wall that has just begun to take the rain, run together on a soaked one.
float da_wall_streaks(float3 wpos, float wet)
{
	const float n = da_wall_noise(wpos * float3(7.0f, 0.7f, 7.0f));
	return lerp(0.35f, 1.0f, smoothstep(0.75f - 0.70f * wet, 1.10f - 0.70f * wet, n));
}

// What the rain map holds at an offset (view space, metres) from the pixel, in metres above the pixel. The pixel's
// own depth carries the bias of m_shadow (CRenderTarget::draw_rain), taken back here.
float da_rain_map_above(float4 shadow_pos, float3 offset, float inv_dz)
{
	const float2 uv = shadow_pos.xy + mul((float3x3)m_shadow, offset).xy;
	return (s_smap.SampleLevel(smp_nofilter, SMAP_TC(uv), 0).x - shadow_pos.z - 0.0001f) * inv_dz;
}

// Depth of the rain map per metre up, inverted.
float da_rain_map_inv_dz(float3 up_v)
{
	const float dz = dot(m_shadow[2].xyz, up_v);
	return 1.0f / (dz + (dz >= 0.0f ? 1e-9f : -1e-9f));
}

// The damp foot of a wall, 0..1: what stands within half a metre over open ground - splashed by the drops that hit it
// and drinking from it, under a roof's edge too. Inside a house the map holds the roof: no damp there.
float da_wall_damp(float4 shadow_pos, float3 N, float3 up_v, float3 wpos)
{
	const float3 flat_n = N - up_v * dot(N, up_v);
	const float up = da_rain_map_above(shadow_pos, normalize(flat_n + 1e-5f) * 0.55f, da_rain_map_inv_dz(up_v));
	// The edge climbs and falls along the wall.
	const float reach = 0.25f + 0.35f * da_wall_noise(wpos * float3(2.7f, 0.0f, 2.7f));
	return up < 0.35f ? saturate(1.0f + up / reach) : 0.0f;
}

// The strip of ground a roof's edge drips on, 0 or 1: open sky over the pixel, and within a step of it, on one side,
// an edge two metres up or more that goes on behind.
float da_roof_drip(float4 shadow_pos, float3 vx, float3 vz, float3 up_v)
{
	const float inv_dz = da_rain_map_inv_dz(up_v);
	const float4 above = float4(da_rain_map_above(shadow_pos, vx * 0.35f, inv_dz),
		da_rain_map_above(shadow_pos, vx * -0.35f, inv_dz), da_rain_map_above(shadow_pos, vz * 0.35f, inv_dz),
		da_rain_map_above(shadow_pos, vz * -0.35f, inv_dz));
	const float top = max(max(above.x, above.y), max(above.z, above.w));
	[branch] if (top < 2.0f || top > 12.0f)
		return 0.0f;
	const float3 side = top == above.x ? vx : top == above.y ? -vx : top == above.z ? vz : -vz;
	return abs(da_rain_map_above(shadow_pos, side * 1.0f, inv_dz) - top) < 0.8f ? 1.0f : 0.0f;
}

#endif // DA_WET_WALLS_H
