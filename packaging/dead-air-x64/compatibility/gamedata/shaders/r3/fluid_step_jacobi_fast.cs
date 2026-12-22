#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
// One Jacobi iteration of the pressure over the divergence and the boundary mask of fluid_step_divergence_mask.cs:
// the arithmetic of fluid_jacobi.ps on the same cells, each neighbour read by its index (the texel a point sample at
// the cell's centre returns) and a boundary neighbour taken from the mask.
#include "fluid_common.h"
#include "fluid_step.h"

float gvk_pressure(int3 cell)
{
	return Texture_pressure.Load(int4(cell, 0)).x;
}

GVK_FLUID_GROUP
void main(uint3 id : SV_DispatchThreadID)
{
	uint3 cell;
	if (!gvk_fluid_cell(id, cell))
		return;
	const int3 c = int3(cell);
	const float pCenter = gvk_pressure(c);
	const float2 rhs = Texture_tempvector.Load(int4(c, 0)).xy;
	const float bC = rhs.x;
	const uint boundary = uint(rhs.y);
	float pL = gvk_pressure(c + int3(-1, 0, 0));
	float pR = gvk_pressure(c + int3(1, 0, 0));
	float pB = gvk_pressure(c + int3(0, -1, 0));
	float pT = gvk_pressure(c + int3(0, 1, 0));
	float pD = gvk_pressure(c + int3(0, 0, -1));
	float pU = gvk_pressure(c + int3(0, 0, 1));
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
	const float p = (pL + pR + pB + pT + pU + pD - bC) / 6.0;
	u_fluid_out[cell] = float4(p, p, p, p);
}
