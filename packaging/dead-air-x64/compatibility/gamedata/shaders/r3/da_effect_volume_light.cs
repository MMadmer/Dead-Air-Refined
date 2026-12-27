#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The light that reaches each part of a volume, a texel for two cells a side: the sun through what of the volume is before it
// and through the volumes that stand before this one, the sky from above, the lamps. It is what particles are lit by (da_particle_light.h), at the scene's exposure.
#include "common.h"
#include "da_particle_light.h"
#include "da_smoke_shadow.h"
#include "da_sampling.h"
#include "da_effect_volume.h"

Texture3D<float> s_dense : register(t0);
Texture3D<float> s_filled : register(t1);
RWTexture3D<float4> u_light : register(u0);

uniform float4 da_volume_frame;	// x: a number of the frame

// The optical depth of the volume along `way`, a metre of the world, from a place in cells to where it ends, `far` metres away.
float depth_along(float3 cell, float3 way, uint steps, float first, out float far)
{
	const float3 along = da_volume_way_to_cells(way);
	const float3 ends = da_volume_ends(cell, along);
	far = max(min(ends.x, min(ends.y, ends.z)), 0.0f);
	// Each step half as long again as the one before: what is near shades the most.
	float sum = 0.0f, at = 0.0f, length = far / ((pow(1.5f, float(steps)) - 1.0f) * 2.0f);
	for (uint i = 0u; i < steps; ++i)
	{
		sum += s_dense.SampleLevel(smp_rtlinear, da_volume_uvw(cell + along * (at + length * first), 2.0f), 0) * length;
		at += length;
		length *= 1.5f;
	}
	return sum;
}

// The lamps of da_particle_lamps, each through what of the volume lies between it and the place: smoke high above a fire gets
// little of its light.
float3 lamps_at(float3 P, float3 cell, float first)
{
	float3 E = 0.0f;
	[branch] if (da_light_grid.x < 0.5f)
		return E;
	DaLightWalk walk = da_light_walk(da_grid_cell(P, da_light_grid_inner, da_light_grid_outer));
	uint i;
	[loop]
	while (da_light_next(walk, i))
	{
		const DaGridLight L = s_da_lights[i];
		const float3 to_lamp = L.pos.xyz - P;
		const float k = L.info.x & DA_LIGHT_SEEN ? da_grid_light_at(L, to_lamp, da_light_falloff) : 0.0f;
		[branch] if (k <= 0.0f)
			continue;
		const float3 along = da_volume_way_to_cells(to_lamp);
		const float3 ends = da_volume_ends(cell, along);
		const float share = clamp(min(ends.x, min(ends.y, ends.z)), 0.0f, 1.0f) / 4.0f;
		float sum = 0.0f;
		for (uint at = 0u; at < 4u; ++at)
			sum += s_dense.SampleLevel(smp_rtlinear, da_volume_uvw(cell + along * (share * (float(at) + first)), 2.0f), 0);
		E += L.color.rgb * (k * da_smoke_through(sum * share * length(to_lamp)));
	}
	return E;
}

// Of the light of a lamp and of the sun smoke sends this much on to all sides, against a surface that faces it.
static const float scattered = 0.35f;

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
	float far;
	[branch] if (vis > 0.003f && dot(da_particle_sun.rgb, 1.0f) > 1e-4f)
	{
		// The map of the smoke's shadow is read where the ray leaves the volume: there it holds the others alone.
		const float depth = depth_along(cell, -L_sun_dir_w.xyz, 8u, first, far);
		const float others = da_smoke_before(mul(m_da_smoke, float4(P - L_sun_dir_w.xyz * far, 1.0f)));
		E = da_particle_sun.rgb * (scattered * vis * lobe * da_smoke_through(depth + others));
	}
	const float3 sky = da_particle_sky();
	E += (sky * sky + da_particle_amb.rgb) * lerp(0.25f, 1.0f, da_smoke_through(depth_along(cell, float3(0.0f, 1.0f, 0.0f), 4u, first, far)));
	E += lamps_at(P, cell, first) * scattered;
	u_light[id] = float4(da_particle_exposed(E), 0.0f);
}
