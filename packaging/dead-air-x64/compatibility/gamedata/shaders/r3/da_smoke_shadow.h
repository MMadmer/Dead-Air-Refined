#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the volumes of effects take from the sun on its way to the world (EffectVolumes.cpp; SmokeShade.h has the same
// arithmetic, change both or neither). One map lies across the sun's light: a texel has the optical depth of the smoke on its
// line and the layer that smoke is in. What stands before the layer is not shaded, what stands in it by its share.
#ifndef DA_SMOKE_SHADOW_H
#define DA_SMOKE_SHADOW_H

Texture2D s_da_smoke;		// x: the optical depth, yz: where the layer begins and ends along the light, metres, each times x
uniform float3x4 m_da_smoke;	// the world -> uv of the map, metres along the light; without smoke every place is outside the map

bool da_smoke_casts() { return any(m_da_smoke[0].xyz != 0.0f); }

// The optical depth between the sun and a place of the map's space.
float da_smoke_before(float3 at)
{
	[branch] if (any(at.xy != saturate(at.xy)))
		return 0.0f;
	const float3 layer = s_da_smoke.SampleLevel(smp_rtlinear, at.xy, 0).xyz;
	const float2 ends = layer.yz / max(layer.x, 1e-4f);
	return layer.x * saturate((at.z - ends.x) / max(ends.y - ends.x, 0.1f));
}

// Light that is scattered again and again goes deeper than the straight way lets it.
float da_smoke_through(float depth) { return max(exp(-depth), 0.6f * exp(-0.3f * depth)); }

// How much of the sun is left at a place of the world.
float da_smoke_transmittance(float3 Pw) { return da_smoke_through(da_smoke_before(mul(m_da_smoke, float4(Pw, 1.0f)))); }

#endif
