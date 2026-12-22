#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The campfire's velocity step (PERF_DESIGN.md F2): fluid_advect_vel_dafire.ps over the cells of the slice draws.
#define main gvk_fluid_ps
#include "fluid_advect_vel_dafire.ps"
#undef main
#include "fluid_step.h"

GVK_FLUID_GROUP
void main(uint3 id : SV_DispatchThreadID)
{
	uint3 cell;
	if (gvk_fluid_cell(id, cell))
		u_fluid_out[cell] = gvk_fluid_ps(gvk_fluid_input(cell));
}
