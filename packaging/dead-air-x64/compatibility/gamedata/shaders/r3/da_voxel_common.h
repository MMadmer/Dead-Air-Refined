#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The voxel terrain (docs/dead-air/VOXEL_TERRAIN.md, "Picture"): the vertices of its chunks, read by index, and the maps
// of its topmost surface. da_voxel.cpp mirrors every layout here.

#ifndef DA_VOXEL_COMMON_H
#define DA_VOXEL_COMMON_H

#include "da_raw_buffer.h"

// The field: xyz its origin, w metres of one part of a voxel (voxel / 128); then x 1 / voxel, yz 1 / the maps' size,
// w the maps' last mip.
uniform float4	da_voxel_field;
uniform float4	da_voxel_map;

float3	voxel_oct	(int2 e8)
{
	const float2 e = max(float2(e8) / 127.0f, -1.0f);
	float3 n = float3(e.x, 1.0f - abs(e.x) - abs(e.y), e.y);
	if (n.y < 0.0f)
		n.xz = (1.0f - abs(n.zx)) * float2(n.x >= 0.0f ? 1.0f : -1.0f, n.z >= 0.0f ? 1.0f : -1.0f);
	return normalize(n);
}

#endif
