#pragma hlsl 2021
#ifndef DA_NIGHT_VISION_H
#define DA_NIGHT_VISION_H


#include "da_light_units.h"
// The night vision (xrEngine/NightVision.h). The amplification is not here: it is in the exposure
// (bloom_luminance_3.ps), so the dark of the scene is lifted before the first tone curve and the scene's target, and the
// exposure meter is the tube's automatic brightness control. This is the tube: what the phosphor screen makes of the
// amplified light - its colour, its ceiling, its grain and its edges. Called by da_display.h before the film curve.

uniform float4 da_nv0; // x - level (0 off), y - the brightest the phosphor gets, z - noise, w - vignette
uniform float4 da_nv1; // rgb - tint of luminance one, a - the share of the scene's own colour
uniform float4 da_nv2; // x - the share of the bloom, y - disturbance, z - the step of the noise's clock, w - aspect

float da_nv_hash(int2 cell, float seed)
{
	uint h = uint(cell.x) * 1597334677u ^ uint(cell.y) * 3812015801u ^ uint(seed) * 2798796415u;
	h = (h ^ (h >> 16)) * 0x45d9f3bu;
	h ^= h >> 15;
	return float(h & 0xffffffu) / 16777215.0f;
}

// A disturbed tube tears: bands of rows slip sideways and the whole picture sways.
float2 da_nv_uv(float2 uv)
{
	[branch] if (da_nv0.x * da_nv2.y > 0.01f)
	{
		const float d = da_nv0.x * da_nv2.y;
		const int row = int(uv.y * 42.0f);
		const float slip = step(1.0f - 0.22f * d, da_nv_hash(int2(row, 7), da_nv2.z)) * (da_nv_hash(int2(row, 19), da_nv2.z) - 0.5f);
		uv.x += d * (slip * 0.035f + 0.0012f * sin(uv.y * 11.0f + da_nv2.z * 0.7f));
	}
	return uv;
}

// The amplified light on the phosphor screen, without what the tube adds of its own. The photocathode sees red better
// than an eye does.
float3 da_nv_phosphor(float3 c)
{
	const float light = max(dot(c, float3(0.40f, 0.47f, 0.13f)), 1e-4f);
	const float lit = da_nv0.y * (1.0f - exp(-light / da_nv0.y));
	// What saturates the phosphor washes out towards white.
	const float3 tint = lerp(da_nv1.rgb, 1.0f, 0.35f * smoothstep(0.45f, 1.0f, lit / da_nv0.y));
	return lerp(tint * lit, c * (lit / light), da_nv1.a);
}

float3 da_night_vision(float3 c, float3 glow, float2 uv)
{
	const float3 tube = da_nv_phosphor(c + glow * da_nv2.x);

	// Few photons make a coarse picture: the grain follows the root of the light and of the amplification, so it is
	// strongest in the dark and nearly gone under a lamp. A mean of zero with a longer bright side, as scintillation is.
	const float gain = s_tonemap.SampleLevel(smp_nofilter, float2(0.5f, 0.5f), 0).x;
	const float2 at = uv * float2(da_nv2.w, 1.0f) * 900.0f;
	const int2 cell = int2(at);
	const float2 f = frac(at);
	const float h = lerp(lerp(da_nv_hash(cell, da_nv2.z), da_nv_hash(cell + int2(1, 0), da_nv2.z), f.x),
		lerp(da_nv_hash(cell + int2(0, 1), da_nv2.z), da_nv_hash(cell + int2(1, 1), da_nv2.z), f.x), f.y);
	const float light = dot(tube, DA_LUMINANCE);
	const float grain = (h * h * 1.5f - 0.44f) * da_nv0.z * (1.0f + da_nv2.y) * (0.07f * sqrt(light * gain) + 0.003f * gain);

	// The image circle: darker towards the corners, and the faint light of the screen's own rim over that.
	const float2 p = (uv * 2.0f - 1.0f) * float2(0.8f, 0.9f);
	const float edge = dot(p, p);
	const float fade = 1.0f - da_nv0.w * smoothstep(0.35f, 1.45f, edge);
	const float rim = 0.03f * da_nv0.w * smoothstep(0.75f, 1.45f, edge);
	const float flutter = 1.0f - 0.35f * da_nv2.y * da_nv_hash(int2(3, 5), da_nv2.z);

	const float3 seen = max((tube + da_nv1.rgb * grain) * (fade * flutter) + da_nv1.rgb * rim, 0.0f);
	return lerp(c + glow, seen, da_nv0.x);
}

#endif
