#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The light that reaches each part of a volume, a texel for two cells a side: the sun through what of the volume is before it,
// the sky from above, the lamps. It is what particles are lit by (da_particle_light.h), at the scene's exposure.
#include "common.h"
#include "da_particle_light.h"
#include "da_sampling.h"
#include "da_effect_volume.h"

Texture3D<float> s_dense : register(t0);
Texture3D<float> s_filled : register(t1);
RWTexture3D<float4> u_light : register(u0);

uniform float4 da_volume_frame;	// x: a number of the frame

// How much of the light comes through along `way`, a metre of the world, from a place in cells.
float through(float3 cell, float3 way, uint steps, float first)
{
	const float3 along = da_volume_way_to_cells(way);
	const float3 ends = (step(0.0f, along) * da_volume_cells - cell) / select(abs(along) < 1e-5f, 1e-5f, along);
	const float far = max(min(ends.x, min(ends.y, ends.z)), 0.0f);
	// Each step half as long again as the one before: what is near shades the most.
	float sum = 0.0f, at = 0.0f, length = far / ((pow(1.5f, float(steps)) - 1.0f) * 2.0f);
	for (uint i = 0u; i < steps; ++i)
	{
		sum += s_dense.SampleLevel(smp_rtlinear, da_volume_uvw(cell + along * (at + length * first), 2.0f), 0) * length;
		at += length;
		length *= 1.5f;
	}
	// Light that is scattered again and again goes deeper than the straight way lets it.
	return max(exp(-sum), 0.6f * exp(-0.3f * sum));
}

float lobe_of(float cosine, float g) { return (1.0f - g * g) / pow(max(1.0f + g * g - 2.0f * g * cosine, 0.01f), 1.5f); }

[numthreads(4, 4, 4)]
void main(uint3 id : SV_DispatchThreadID)
{
	const float3 cell = (float3(id) + 0.5f) * 2.0f;
	if (any(cell > da_volume_cells + 1.0f))
		return;
	[branch] if (s_filled.SampleLevel(smp_rtlinear, da_volume_uvw(cell, 4.0f), 0) <= 0.0f)
	{
		u_light[id] = 0.0f;
		return;
	}
	const float3 P = da_volume_to_world(cell), V = normalize(P - eye_position);
	const float first = frac(da_ign(float2(id.xy) + 7.0f * float(id.z)) + da_volume_frame.x);
	const float g = da_volume_media.x, toward = dot(V, -L_sun_dir_w.xyz);
	// Forward for the most part, a little back: smoke before the sun has a bright rim.
	const float lobe = lerp(lobe_of(toward, g), lobe_of(toward, -0.3f * g), 0.35f);
	float3 E = 0.0f;
	const float vis = da_particle_sun_vis(P);
	[branch] if (vis > 0.003f && dot(da_particle_sun.rgb, 1.0f) > 1e-4f)
		E = da_particle_sun.rgb * (0.35f * vis * lobe * through(cell, -L_sun_dir_w.xyz, 8u, first));
	const float3 sky = da_particle_sky();
	E += (sky * sky + da_particle_amb.rgb) * lerp(0.25f, 1.0f, through(cell, float3(0.0f, 1.0f, 0.0f), 4u, first));
	E += da_particle_lamps(P, V, 0.0f);
	u_light[id] = float4(da_particle_exposed(E), 0.0f);
}
