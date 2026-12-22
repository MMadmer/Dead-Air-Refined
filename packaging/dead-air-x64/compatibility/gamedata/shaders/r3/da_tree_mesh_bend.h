#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bushes' bends (docs/dead-air/SHRUBS.md, "Interactivity"): a bush's SpeedTree model bends by its bones - its
// stems, their limbs and the twigs on them, each an axis that turns about its own base under the wind and the motors
// (a body, a shot, a blast) and carries what hangs from it. Every axis of every bush of the frame is bent once
// (da_tree_mesh_bend.cs) into a record; a vertex, a leaf and a flower read the record of the axis they sit on.
//
// A bush bends as finely as it is seen (da_shrub_inst word 26, da_trees.cpp bend_detail): an axis of level l turns
// while the detail is over l, less and less as it falls to it, and an axis past the bush's first I.axis_count - they go
// by their levels - rides its parent where it hangs.
//
// An axis (32 bytes, da_trees.cpp build_axes): its base xyz (model space); its parent (16 bits, 0xFFFF none) | where
// on the parent it hangs (16 bits, a share of its length); its direction (octahedral); its length | its flex (half
// floats); its frequency (half float) | its phase (16 bits); its level.
// A record (48 bytes): the turns of the axes it hangs from composed into a rotation (xyzw) and a translation (xyz),
// its own turn's axis (octahedral), its base in the world, its own turn's angle at its tip.

#ifndef DA_TREE_MESH_BEND_H
#define DA_TREE_MESH_BEND_H

#define PLANT_NO_AXIS		0xFFFFu
#define PLANT_AXIS_REC		32
#define PLANT_BEND_REC		48
// The levels an axis can be past its root.
#define PLANT_LEVELS		6u

// x the first record of the frame before's, y how many of this frame's have one there (the nearest bushes').
uniform float4	da_plant_bend;

struct plant_bend
{
	bool	on;
	float3	base, k;	// its own turn: about `k` through `base`, by its sine and cosine at the point's share
	float	sn, cs;
	float4	Q;			// what it hangs from
	float3	T;
};

// The bend of what sits at `word` (the axis, 16 bits | the share of its length, 16 bits) of a bush, now or a frame
// back; none in the rain map, where every plant stands at rest.
plant_bend	plant_bend_of	(shrub_inst I, uint word, bool prev)
{
	plant_bend B = (plant_bend)0;
	[branch] if (I.axis_bend == 0xFFFFFFFFu || I.axis_count == 0u || da_shrub_draw.w > 3.5f)
		return B;
	uint axis = word & 0xFFFFu;
	float share = float(word >> 16) * (1.0f / 65535.0f);
	[loop] for (uint l = 0u; l < PLANT_LEVELS && axis >= I.axis_count; ++l)
	{
		const uint up = da_shrub_axes.Load((I.axis0 + axis) * PLANT_AXIS_REC + 12u);
		axis = up & 0xFFFFu;
		share = float(up >> 16) * (1.0f / 65535.0f);
	}
	if (axis >= I.axis_count)
		return B;
	uint r = I.axis_bend + axis;
	if (prev && r < uint(da_plant_bend.y))
		r += uint(da_plant_bend.x);
	const uint at = r * PLANT_BEND_REC;
	const uint4 a = DA_LOAD4(da_shrub_bend, at), b = DA_LOAD4(da_shrub_bend, at + 16u), c = DA_LOAD4(da_shrub_bend, at + 32u);
	B.on = true;
	B.Q = asfloat(a);
	B.T = asfloat(b.xyz);
	B.k = shrub_oct(b.w);
	B.base = asfloat(c.xyz);
	sincos(asfloat(c.w) * sqrt(share), B.sn, B.cs);
	return B;
}

float3	plant_bend_dir	(plant_bend B, float3 d)
{
	return shrub_qrot(B.Q, shrub_rotate(d, B.k, B.sn, B.cs));
}
float3	plant_bend_pos	(plant_bend B, float3 q)
{
	return shrub_qrot(B.Q, B.base + shrub_rotate(q - B.base, B.k, B.sn, B.cs)) + B.T;
}

#endif
