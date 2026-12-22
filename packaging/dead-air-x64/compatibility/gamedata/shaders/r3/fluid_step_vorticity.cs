#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The vorticity (PERF_DESIGN.md F2): fluid_vorticity.ps over the cells of the slice draws.
#define main gvk_fluid_ps
#include "fluid_vorticity.ps"
#undef main
#include "fluid_step.h"

GVK_FLUID_GROUP
void main(uint3 id : SV_DispatchThreadID)
{
	uint3 cell;
	// The pixel shader leaves w unwritten, which a draw stores as whatever the driver makes of it and a
	// storage write may not: w is zero here, the target's clear value.
	if (gvk_fluid_cell(id, cell))
		u_fluid_out[cell] = float4(gvk_fluid_ps(gvk_fluid_input(cell)).xyz, 0.0);
}
