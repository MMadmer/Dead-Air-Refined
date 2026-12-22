#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The vorticity confinement force, added to the velocity (PERF_DESIGN.md F2): fluid_confinement.ps over the cells of the slice draws.
#define main gvk_fluid_ps
#include "fluid_confinement.ps"
#undef main
#include "fluid_step.h"

GVK_FLUID_GROUP
void main(uint3 id : SV_DispatchThreadID)
{
	uint3 cell;
	// The draw blended this pass additively (ONE, ONE) into the velocity. The pixel shader leaves the force's
	// w unwritten; it adds nothing here, so the velocity's w stays as it was.
	if (gvk_fluid_cell(id, cell))
		u_fluid_out[cell] = u_fluid_out[cell] + float4(gvk_fluid_ps(gvk_fluid_input(cell)).xyz, 0.0);
}
