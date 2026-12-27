#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a metre of each cell sends to the eye and how much of the light behind it that metre takes away: all that the march
// reads. Of a liquid the light its surface shows.
#include "common.h"
#include "da_effect_volume.h"
#include "da_effect_volume_cells.h"

Texture3D<float4> s_light : register(t1);
RWTexture3D<float4> u_mix : register(u0);
RWTexture3D<float3> u_glows : register(u1);
RWTexture3D<float> u_walls : register(u2);

[numthreads(4, 4, 4)]
void main(uint3 brick : SV_GroupID, uint3 at : SV_GroupThreadID)
{
	const uint3 id = brick * 4u + at;
	const VolumeCell cell = da_volume_cell(brick, at);
	const bool crisp = da_volume_glows.w > 1.0f;
	const float3 light = s_light.SampleLevel(smp_rtlinear, da_volume_uvw(float3(id) + 0.5f, 2.0f), 0).rgb;
	const float3 sent = pow(max(cell.color, 0.0f), 2.2f) * light;
	u_mix[id] = float4((crisp ? 0.0f : cell.glow) + sent * (da_volume_media.y > 0.0f ? 1.0f : cell.density), cell.density);
	u_walls[id] = cell.wall;
	// Between two cells it falls off by the power it is kept under: a tongue ends within a part of a cell.
	if (crisp)
		u_glows[id] = cell.glow * pow(max(max(cell.glow.r, max(cell.glow.g, cell.glow.b)), 1e-6f), 1.0f / da_volume_glows.w - 1.0f);
}
