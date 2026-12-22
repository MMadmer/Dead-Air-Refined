#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The projection of the velocity (PERF_DESIGN.md F2): fluid_project.ps over the cells of the slice draws.
#define main gvk_fluid_ps
#include "fluid_project.ps"
#undef main
#include "fluid_step.h"

GVK_FLUID_GROUP
void main(uint3 id : SV_DispatchThreadID)
{
	uint3 cell;
	// The pixel shader leaves the projected velocity's w unwritten (the obstacle branch returns the obstacle's,
	// zero for the campfire): w is zero here.
	if (gvk_fluid_cell(id, cell))
		u_fluid_out[cell] = float4(gvk_fluid_ps(gvk_fluid_input(cell)).xyz, 0.0);
}
