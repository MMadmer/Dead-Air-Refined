#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The voxel terrain's topmost surface for the passes that work on the ground from above (docs/dead-air/VOXEL_TERRAIN.md,
// "Ground"): its height and the material there, beside the collision mesh. The Vulkan renderer's alone
// (da_voxel.cpp da_voxel_ground_constants); without a terrain every place lies outside it.

#ifndef DA_VOXEL_GROUND_H
#define DA_VOXEL_GROUND_H

Texture2D<float>	s_vx_heights	: register(t12);	// R16_UNORM, a texel a column
Texture2D<uint>		s_vx_ids		: register(t13);	// the material

uniform float4	da_vx_place;	// xyz the terrain's corner, w columns a metre (0: no terrain)
uniform float4	da_vx_form;		// xy columns, z metres of the heights' whole range
uniform float4	da_vx_grass;	// the materials grass may grow on, a bit each: x the low sixteen, y the high

// The surface under p (world xz) and its rise a metre along x and z; false outside the terrain.
bool	voxel_ground	(float2 p, out float y, out float2 slope)
{
	y = 0.0f;
	slope = 0.0f;
	[branch] if (da_vx_place.w <= 0.0f)
		return false;
	const float2 c = (p - da_vx_place.xz) * da_vx_place.w;
	if (any(c < 0.0f) || any(c > da_vx_form.xy))
		return false;
	const int2 last = int2(da_vx_form.xy) - 1;
	const int2 a = min(int2(c), last);
	const int2 b = min(a + 1, last);
	const float2 f = saturate(c - float2(a));
	const float h00 = s_vx_heights.Load(int3(a, 0)), h10 = s_vx_heights.Load(int3(b.x, a.y, 0));
	const float h01 = s_vx_heights.Load(int3(a.x, b.y, 0)), h11 = s_vx_heights.Load(int3(b, 0));
	y = da_vx_place.y + lerp(lerp(h00, h10, f.x), lerp(h01, h11, f.x), f.y) * da_vx_form.z;
	slope = float2(lerp(h10 - h00, h11 - h01, f.y), lerp(h01 - h00, h11 - h10, f.x)) * (da_vx_form.z * da_vx_place.w);
	return true;
}

// May grass grow on the material at p? The border of two materials is as rough as the drawn one.
bool	voxel_grass		(float2 p)
{
	const float2 r = frac(sin(float2(dot(p, float2(12.9898f, 78.233f)), dot(p, float2(39.3461f, 11.135f)))) * 43758.5453f);
	const int2 c = clamp(int2(floor((p - da_vx_place.xz) * da_vx_place.w + r)), int2(0, 0), int2(da_vx_form.xy) - 1);
	const uint id = s_vx_ids.Load(int3(c, 0)) & 31u;
	const uint mask = uint(da_vx_grass.x) | (uint(da_vx_grass.y) << 16);
	return ((mask >> id) & 1u) != 0u;
}

#endif
