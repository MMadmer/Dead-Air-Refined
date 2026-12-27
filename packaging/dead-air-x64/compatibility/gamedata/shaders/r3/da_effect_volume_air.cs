#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How dense the smoke of a volume is goes into a grid over the view (da_froxel.h): da_froxel_integrate.cs dims by it the light
// the air scatters behind the smoke. The volumes add up.
#include "common.h"
#define DA_FROXEL_NO_SAMPLE
#include "da_froxel.h"
#include "da_effect_volume.h"

Texture3D<float> s_dense : register(t0);
RWTexture3D<float> u_air : register(u0);

uniform float4x4 m_froxel_v2w;	// view -> world
uniform float4 da_smoke_box;	// the first cell of the grid the volume is in

// Four places in a cell of the grid, no two of them alike in any of its three ways.
static const float3 places[4] = {float3(0.375f, 0.125f, 0.125f), float3(0.875f, 0.375f, 0.375f), float3(0.125f, 0.625f, 0.625f), float3(0.625f, 0.875f, 0.875f)};

[numthreads(4, 4, 4)]
void main(uint3 id : SV_DispatchThreadID)
{
	const uint3 at = uint3(da_smoke_box.xyz) + id;
	if (any(at >= uint3(da_froxel_grid.xyz)))
		return;
	float sum = 0.0f;
	for (uint i = 0u; i < 4u; ++i)
	{
		const float3 place = float3(at) + places[i];
		const float3 P = da_froxel_view(place.xy / da_froxel_grid.xy, da_froxel_depth(place.z));
		const float3 cell = da_volume_to_cells(mul(m_froxel_v2w, float4(P, 1.0f)).xyz);
		[branch] if (all(cell > 0.0f) && all(cell < da_volume_cells))
			sum += s_dense.SampleLevel(smp_rtlinear, da_volume_uvw(cell, 2.0f), 0) * da_volume_face(cell);
	}
	if (sum > 0.0f)
		u_air[at] += sum * 0.25f * da_volume_corner.w;
}
