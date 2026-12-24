#pragma hlsl 2021
#ifndef DA_LV_LAMP_H
#define DA_LV_LAMP_H

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The lamps' records and projectors for the passes that shade with them (da_light_volumes.h): the volumes on the surfaces
// (da_light_volume.ps) and the froxels of the air (da_froxel_lamps.cs). The engine binds both by slot
// (da_light_volumes.cpp).

#include "da_light_volumes.h"

DA_RAW(da_lv_lights, t16);

Texture2D s_proj0 : register(t18);
Texture2D s_proj1 : register(t19);
Texture2D s_proj2 : register(t20);
Texture2D s_proj3 : register(t21);
Texture2D s_proj4 : register(t22);
Texture2D s_proj5 : register(t23);
Texture2D s_proj6 : register(t24);
Texture2D s_proj7 : register(t25);
Texture2D s_proj8 : register(t26);
Texture2D s_proj9 : register(t27);
Texture2D s_proj10 : register(t28);

// The world's x, y and z in view space: the cube faces of the point lamps ([0].w the share of one traced ray).
uniform float4 da_lv_axes[3];

float4 da_lv_projector(uint slot, float2 uv, float2 dx, float2 dy)
{
	switch (slot)
	{
	case 0u: return s_proj0.SampleGrad(smp_rtlinear, uv, dx, dy);
	case 1u: return s_proj1.SampleGrad(smp_rtlinear, uv, dx, dy);
	case 2u: return s_proj2.SampleGrad(smp_rtlinear, uv, dx, dy);
	case 3u: return s_proj3.SampleGrad(smp_rtlinear, uv, dx, dy);
	case 4u: return s_proj4.SampleGrad(smp_rtlinear, uv, dx, dy);
	case 5u: return s_proj5.SampleGrad(smp_rtlinear, uv, dx, dy);
	case 6u: return s_proj6.SampleGrad(smp_rtlinear, uv, dx, dy);
	case 7u: return s_proj7.SampleGrad(smp_rtlinear, uv, dx, dy);
	case 8u: return s_proj8.SampleGrad(smp_rtlinear, uv, dx, dy);
	case 9u: return s_proj9.SampleGrad(smp_rtlinear, uv, dx, dy);
	default: return s_proj10.SampleGrad(smp_rtlinear, uv, dx, dy);
	}
}

// The cube face (0..5: +x, -x, +y, -y, +z, -z) a view-space vector from a point lamp falls in.
uint da_lv_face(float3 d)
{
	const float3 w = float3(dot(d, da_lv_axes[0].xyz), dot(d, da_lv_axes[1].xyz), dot(d, da_lv_axes[2].xyz));
	const float3 a = abs(w);
	if (a.x >= a.y && a.x >= a.z)
		return w.x >= 0.0f ? 0u : 1u;
	if (a.y >= a.z)
		return w.y >= 0.0f ? 2u : 3u;
	return w.z >= 0.0f ? 4u : 5u;
}

#endif // DA_LV_LAMP_H
