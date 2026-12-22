#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
// Two Jacobi iterations of fluid_step_jacobi_fast.cs in one dispatch: an 8x8x8 brick of cells with two cells of halo
// read once into group memory, the first iteration over the brick and one cell round it, the second over the brick.
// The first iteration's cells are rounded to the half float the volume between two single iterations holds, and its
// outer layer is that volume's: zeros (no kernel writes it). Two iterations here are the two dispatches' values.
#include "fluid_common.h"
#include "fluid_step.h"

#define JP_IN 12
#define JP_MID 10

groupshared float jp_in[JP_IN * JP_IN * JP_IN];
groupshared float jp_mid[JP_MID * JP_MID * JP_MID];

float jp_iteration(float pCenter, float pL, float pR, float pB, float pT, float pD, float pU, float2 rhs)
{
	const float bC = rhs.x;
	const uint boundary = uint(rhs.y);
	if ((boundary & 1u) != 0u)
		pL = pCenter;
	if ((boundary & 2u) != 0u)
		pR = pCenter;
	if ((boundary & 4u) != 0u)
		pB = pCenter;
	if ((boundary & 8u) != 0u)
		pT = pCenter;
	if ((boundary & 16u) != 0u)
		pD = pCenter;
	if ((boundary & 32u) != 0u)
		pU = pCenter;
	return (pL + pR + pB + pT + pU + pD - bC) / 6.0;
}

bool jp_inner(int3 cell, int3 size)
{
	return all(cell >= 1) && all(cell < size - 1);
}

[numthreads(8, 8, 8)]
void main(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex)
{
	const int3 size = int3(textureWidth, textureHeight, textureDepth);
	const int3 first = int3(group) * 8 + 1;
	const int3 base = first - 2;

	for (uint i = index; i < JP_IN * JP_IN * JP_IN; i += 512u)
	{
		const int3 cell = base + int3(i % JP_IN, (i / JP_IN) % JP_IN, i / (JP_IN * JP_IN));
		float p = 0.0;
		[branch] if (all(cell >= 0) && all(cell < size))
			p = Texture_pressure.Load(int4(cell, 0)).x;
		jp_in[i] = p;
	}
	GroupMemoryBarrierWithGroupSync();

	for (uint j = index; j < JP_MID * JP_MID * JP_MID; j += 512u)
	{
		const int3 l = int3(j % JP_MID, (j / JP_MID) % JP_MID, j / (JP_MID * JP_MID));
		const int3 cell = base + 1 + l;
		float p = 0.0;
		[branch] if (jp_inner(cell, size))
		{
			const uint c = (l.z + 1) * JP_IN * JP_IN + (l.y + 1) * JP_IN + (l.x + 1);
			p = jp_iteration(jp_in[c], jp_in[c - 1], jp_in[c + 1], jp_in[c - JP_IN], jp_in[c + JP_IN],
				jp_in[c - JP_IN * JP_IN], jp_in[c + JP_IN * JP_IN], Texture_tempvector.Load(int4(cell, 0)).xy);
			p = f16tof32(f32tof16(p));
		}
		jp_mid[j] = p;
	}
	GroupMemoryBarrierWithGroupSync();

	const int3 cell = first + int3(thread);
	[branch] if (!jp_inner(cell, size))
		return;
	const uint m = (thread.z + 1) * JP_MID * JP_MID + (thread.y + 1) * JP_MID + (thread.x + 1);
	const float p = jp_iteration(jp_mid[m], jp_mid[m - 1], jp_mid[m + 1], jp_mid[m - JP_MID], jp_mid[m + JP_MID],
		jp_mid[m - JP_MID * JP_MID], jp_mid[m + JP_MID * JP_MID], Texture_tempvector.Load(int4(cell, 0)).xy);
	u_fluid_out[uint3(cell)] = float4(p, p, p, p);
}
