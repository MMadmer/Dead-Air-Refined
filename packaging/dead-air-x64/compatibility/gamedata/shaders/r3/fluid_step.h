#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The compute twin of the slice draws of the fluid simulation (fluid_grid.vs, fluid_array.gs; PERF_DESIGN.md F2).
// A kernel includes a step's pixel shader with its entry renamed to gvk_fluid_ps, then this file, and runs that
// function once per cell the draws cover, on the input the rasterizer would interpolate for that cell.
#ifndef FLUID_STEP_H
#define FLUID_STEP_H

RWTexture3D<float4> u_fluid_out : register(u0);

// A slice's quad spans the cells 1..size-1 in x and y, so a pixel centre lies half a cell past its cell; the slice
// index is the cell's z. The texture coordinates and the neighbours are those of fluid_grid.vs.
p_fluidsim gvk_fluid_input(uint3 cell)
{
	p_fluidsim o;
	o.cell0 = float3(cell.x + 0.5, cell.y + 0.5, cell.z);
	o.texcoords = float3(o.cell0.x / textureWidth, o.cell0.y / textureHeight, (o.cell0.z + 0.5) / textureDepth);

	const float invW = 1.0 / textureWidth;
	const float invH = 1.0 / textureHeight;
	const float invD = 1.0 / textureDepth;
	o.LR = float2(o.texcoords.x - invW, o.texcoords.x + invW);
	o.BT = float2(o.texcoords.y - invH, o.texcoords.y + invH);
	o.DU = float2(o.texcoords.z - invD, o.texcoords.z + invD);
	return o;
}

// The cells the slice draws write: 1..size-2 on every axis. The dispatch starts at cell 1.
bool gvk_fluid_cell(uint3 id, out uint3 cell)
{
	cell = id + 1;
	return all(float3(cell) < float3(textureWidth, textureHeight, textureDepth) - 1.0);
}

#define GVK_FLUID_GROUP [numthreads(4, 4, 4)]

#endif
