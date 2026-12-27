#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ray of a pixel through a volume. Distances along it are view depths.
#ifndef DA_EFFECT_VOLUME_RAY_H
#define DA_EFFECT_VOLUME_RAY_H

#include "da_effect_volume.h"

#define DA_VOLUME_SKY	100000.0f

uniform float4 da_volume_view;	// as pos_decompression_params, of the view the volume is seen in: the scene's or the hands'

struct VolumeRay
{
	float3 world;		// in the world, for a metre of depth
	float3 from, along;	// the same in cells
	float metres;		// of a metre of depth
	float begin, end;	// what of it is in the box
};

VolumeRay da_volume_ray(float2 pixel, float scene)
{
	VolumeRay ray;
	const float3 view = float3(pixel * da_volume_view.zw - da_volume_view.xy, 1.0f);
	ray.world = mul(view, (float3x3)m_V);
	ray.from = da_volume_to_cells(eye_position);
	ray.along = da_volume_way_to_cells(ray.world);
	ray.metres = length(ray.world);
	const float3 along = select(abs(ray.along) < 1e-6f, 1e-6f, ray.along);
	const float3 a = -ray.from / along, b = (da_volume_cells - ray.from) / along;
	const float3 least = min(a, b), most = max(a, b);
	ray.begin = max(max(least.x, max(least.y, least.z)), 0.05f);
	ray.end = min(min(most.x, min(most.y, most.z)), scene);
	return ray;
}

float da_volume_scene(int2 pixel)
{
	const float z = da_view_z(pixel, s_position.Load(int3(pixel, 0)).z);
	return z > 0.001f ? z : DA_VOLUME_SKY;
}

#endif
