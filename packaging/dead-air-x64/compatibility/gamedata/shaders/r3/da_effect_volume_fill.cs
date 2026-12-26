#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The records of a grid's cells become textures: how dense it is, a texel for two cells a side, and whether anything is in a
// brick at all. A group is a brick, a page of the records.
#include "common.h"
#include "da_effect_volume.h"
#include "da_effect_volume_cells.h"

RWTexture3D<float> u_dense : register(u0);
RWTexture3D<float> u_filled : register(u1);

groupshared uint filled;

[numthreads(2, 2, 2)]
void main(uint3 brick : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex)
{
	if (lane == 0u)
		filled = 0u;
	GroupMemoryBarrierWithGroupSync();
	float sum = 0.0f, greatest = 0.0f;
	for (uint i = 0u; i < 8u; ++i)
	{
		const VolumeCell cell = da_volume_cell(brick, at * 2u + uint3(i & 1u, i >> 1 & 1u, i >> 2));
		sum += cell.density;
		greatest = max(greatest, max(cell.density, max(cell.glow.r, max(cell.glow.g, cell.glow.b))));
	}
	u_dense[brick * 2u + at] = sum * 0.125f;
	uint before;
	InterlockedMax(filled, asuint(greatest), before);
	GroupMemoryBarrierWithGroupSync();
	if (lane == 0u)
		u_filled[brick] = asfloat(filled);
}
