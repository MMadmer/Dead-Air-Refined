#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
// The campfire's divergence with the pressure's boundary mask beside it: fluid_divergence_dafire.ps in the first
// channel, and in the second the neighbours fluid_jacobi.ps would find to be boundary cells, one bit each (left,
// right, bottom, top, down, up). The pressure's iterations read the mask instead of asking the obstacles six times
// a cell each (fluid_step_jacobi_fast.cs).
#define main gvk_fluid_ps
#include "fluid_divergence_dafire.ps"
#undef main
#include "fluid_step.h"

GVK_FLUID_GROUP
void main(uint3 id : SV_DispatchThreadID)
{
	uint3 cell;
	if (!gvk_fluid_cell(id, cell))
		return;
	const p_fluidsim input = gvk_fluid_input(cell);
	float mask = 0.0;
	if (IsBoundaryCell(LEFTCELL))
		mask += 1.0;
	if (IsBoundaryCell(RIGHTCELL))
		mask += 2.0;
	if (IsBoundaryCell(BOTTOMCELL))
		mask += 4.0;
	if (IsBoundaryCell(TOPCELL))
		mask += 8.0;
	if (IsBoundaryCell(DOWNCELL))
		mask += 16.0;
	if (IsBoundaryCell(UPCELL))
		mask += 32.0;
	u_fluid_out[cell] = float4(gvk_fluid_ps(input).x, mask, 0.0, 0.0);
}
