#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The seam between two of the sun's cascades (r4_rendertarget_accum_direct.cpp): over the outer band of a map's square its
// light goes over into the next map's, both drawn there and added by their shares. Each map holds its own casters (the
// vegetation's leaves near, its clusters in the middle, its blobs far), so a hard seam showed the shadows round the
// player sharpening into detail at once as it swept over them.

#ifndef DA_SUN_SEAM_H
#define DA_SUN_SEAM_H

// x: the band (a share of the map's half-width), y: 1 the pass of the band alone, z: 1 a next cascade takes the band
// over, w: 1 a previous cascade's band goes over into this one.
uniform float4		da_sun_blend;
uniform float4x4	m_shadow_next;
uniform float4x4	m_shadow_prev;

// How far a map's light has gone over into the next one's at the pixel: 0 inside, 1 from its edge on.
float	da_sun_gone	(float4 PS)
{
	const float3 uv = PS.xyz / PS.w;
	const float edge = max(abs(uv.x - 0.5f), abs(uv.y - 0.5f)) * 2.0f;
	const float w = saturate((edge - (1.0f - da_sun_blend.x)) / max(da_sun_blend.x, 1e-4f));
	return (uv.z < 0.0f || uv.z > 1.0f) ? 1.0f : w;
}

// The share of it this map hands over at P4 (PS: in this map); none where the next one does not hold the pixel.
float	da_sun_handed	(float4 P4, float4 PS)
{
	[branch] if (da_sun_blend.z < 0.5f)
		return 0.0f;
	const float4 PN = mul(m_shadow_next, P4);
	const float2 un = PN.xy / PN.w;
	return max(abs(un.x - 0.5f), abs(un.y - 0.5f)) < 0.49f ? da_sun_gone(PS) : 0.0f;
}

// The share of the sun's light this pass carries at P4.
float	da_sun_share	(float4 P4, float4 PS)
{
	float k = 1.0f;
	[branch] if (da_sun_blend.w > 0.5f)
		k = da_sun_gone(mul(m_shadow_prev, P4));
	[branch] if (da_sun_blend.y > 0.5f)
		k *= 1.0f - da_sun_handed(P4, PS);
	return k;
}

#endif // DA_SUN_SEAM_H
