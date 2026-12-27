#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The volume of a grid of an effect (EffectVolumes.cpp): what its passes share. A place in it is told in cells from its corner.
// The textures are the same for all volumes, one after another: a volume takes the corner of them that it needs.
#ifndef DA_EFFECT_VOLUME_H
#define DA_EFFECT_VOLUME_H

uniform float4 da_volume_corner;	// in the world; w: how much of it is shown
uniform float4 da_volume_x;			// its edges in the world; w: the cells along each
uniform float4 da_volume_y;
uniform float4 da_volume_z;
uniform float4 da_volume_in_x;		// a place of the world in cells: dot(xyz, P) + w
uniform float4 da_volume_in_y;
uniform float4 da_volume_in_z;
uniform float4 da_volume_texel;		// a cell of the texture that has one for each, w: metres of a cell
uniform float4 da_volume_media;		// x: the sun's lobe, y: where the surface of a liquid is (0: none), z: how soft the faces are, cells, w: the brightest it gets (0: any)
uniform float4 da_volume_detail;	// x: cells the noise folds it by, y: tiles of the noise a metre, z: the noise's rise, tiles, w: how much of its glow a surface takes
uniform float4 da_volume_glows;		// xyz: a cell of the texture of what glows, w: the power it is kept under, 1: it is with the rest
uniform float4 da_volume_absorb;	// rgb: of a liquid, a metre, w: how milky it is, a metre
uniform float4 da_volume_step;		// x: cells of a step, y: pixels of the picture for one of the march, zw: the size of the picture

static const float3 da_volume_cells = float3(da_volume_x.w, da_volume_y.w, da_volume_z.w);

float3 da_volume_to_cells(float3 P)
{
	return float3(dot(da_volume_in_x.xyz, P) + da_volume_in_x.w, dot(da_volume_in_y.xyz, P) + da_volume_in_y.w, dot(da_volume_in_z.xyz, P) + da_volume_in_z.w);
}
float3 da_volume_way_to_cells(float3 V) { return float3(dot(da_volume_in_x.xyz, V), dot(da_volume_in_y.xyz, V), dot(da_volume_in_z.xyz, V)); }
// How many times `along` it is from a place in cells to each of the faces it goes to.
float3 da_volume_ends(float3 cell, float3 along)
{
	const float3 safe = select(abs(along) < 1e-5f, 1e-5f, along);
	return (step(0.0f, safe) * da_volume_cells - cell) / safe;
}
float3 da_volume_to_world(float3 cell)
{
	const float3 k = cell / da_volume_cells;
	return da_volume_corner.xyz + da_volume_x.xyz * k.x + da_volume_y.xyz * k.y + da_volume_z.xyz * k.z;
}

// Where a cell's own middle, or a place between them, is in a texture that has a texel for each `of` cells a side.
float3 da_volume_uvw(float3 cell, float of) { return clamp(cell / of, 0.5f, ceil(da_volume_cells / of) - 0.5f) * of * da_volume_texel.xyz; }

// Nothing is cut off square where the grid ends: the faces are soft and the corners between them round.
float da_volume_face(float3 cell)
{
	const float3 past = saturate(1.0f - min(cell, da_volume_cells - cell) / max(da_volume_media.z, 0.01f));
	return smoothstep(0.0f, 1.0f, 1.0f - length(past));
}

#endif
