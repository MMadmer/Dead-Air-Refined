// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The trees' SpeedTree models (docs/dead-air/TREES.md, "SpeedTree models"): a model's mesh drawn instanced, a level of
// detail a draw, each tree a record of the frame's instances (da_shrub_inst) through the draw's items. The vertices
// are the model's (da_trees.cpp pack_vertex), in its own metres: the tree's fit to its stock kind is the record's scale
// over its transform's. Included after da_shrub_wood_vs.h or da_shrub_leaf_vs.h, whose pixel shaders draw them.

#ifndef DA_TREE_MESH_VS_H
#define DA_TREE_MESH_VS_H

ByteAddressBuffer	da_tree_mesh_v		: register(t7);	// the meshes' vertices, 36 bytes each
ByteAddressBuffer	da_tree_mesh_leaf	: register(t8);	// the leaves' records, 32 bytes each (da_tree_mesh_leaf_vs.h)
ByteAddressBuffer	da_tree_mesh_item	: register(t9);	// the draw's items: the record and the word (8 bytes each)

uniform float4	da_tree_mesh;	// three integers' bits: x the draw's first vertex, y its first item, z the model's first leaf record
uniform float4	da_tree_mesh_b;	// xyz the crown's middle (model space), w the model's height (m)
// The foliage's thinning (da_trees.cpp Mesh::leaf_levels): x the leaves a tree wears whole, y and z the scale of a tree
// at z - max(1, y exp(z z)) -, w the preset's growth of every leaf.
uniform float4	da_tree_mesh_lod;

struct tree_mesh_vtx
{
	float3	p;
	float3	next;	// the wood's: the next level's place's offset
	float	ao;
	uint	flags;	// 1 the file's binormal mirrored; the wood's: bits 1-2 the bone's order off the trunk, bits 3-7 the
					// radius's code; the foliage's: 2 a triangle's first vertex
	float3	n;
	float3	d;		// the wood's texture's v direction, the foliage's +u
	float2	uv;		// the wood's in the model's metres
	uint	w8;		// the wood's limb word, the foliage's leaf
};

tree_mesh_vtx	tree_mesh_load	(uint v)
{
	const uint4 a = da_tree_mesh_v.Load4(v * 36u), b = da_tree_mesh_v.Load4(v * 36u + 16u);
	tree_mesh_vtx V;
	V.p = asfloat(a.xyz);
	V.next = float3(shrub_h2(a.w), f16tof32(b.x & 0xFFFFu));
	V.ao = float((b.x >> 16) & 0xFFu) / 255.0f;
	V.flags = b.x >> 24;
	V.n = shrub_oct(b.y);
	V.d = shrub_oct(b.z);
	V.uv = shrub_h2(b.w);
	V.w8 = da_tree_mesh_v.Load(v * 36u + 32u);
	return V;
}

// The draw's tree iid: its item (x its record, y its word, da_trees.cpp item_word); the word's parts - the wood's morph
// toward the next level (0 .. 1, 8 bits), the foliage's z (0 .. 1, 12 bits) and the fade into the billboard (1 whole ..
// 0 gone, 12 bits).
uint2	tree_mesh_item	(uint iid)
{
	return da_tree_mesh_item.Load2((asuint(da_tree_mesh.y) + iid) * 8u);
}
float	tree_mesh_morph	(uint w)	{ return float(w & 0xFFu) / 255.0f; }
float	tree_mesh_z		(uint w)	{ return float((w >> 8) & 0xFFFu) / 4095.0f; }
float	tree_mesh_fade	(uint w)	{ return float(w >> 20) / 4095.0f; }

// The model's metres to the template's: the record's scale over the transform's.
float	tree_mesh_fit	(shrub_inst I)
{
	return I.scale / max(pow(abs(determinant((float3x3)I.xf)), 1.0f / 3.0f), 1e-5f);
}

// A limb's sway (the bones' measures, da_st9.h): across its horizontal axis with the trunk's push and on its own
// oscillator, and a smaller nod, by its weight and its length - longer limbs swing further and slower. word: the limb
// (weight, phase, axis heading, length in decimetres of the model). None in the rain map.
float3	tree_mesh_limb	(float3 q, shrub_inst I, uint word, bool prev)
{
	const float w = float(word & 0xFFu) / 255.0f;
	[branch] if (da_shrub_draw.w > 3.5f || w <= 0.0f)
		return q;
	const float phase = float((word >> 8) & 0xFFu) / 255.0f;
	const float heading = float((word >> 16) & 0xFFu) * (6.2831853f / 256.0f);
	const float len = float(word >> 24) * 0.1f * I.scale;
	float3 axis = shrub_world_dir(I, float3(cos(heading), 0.0f, sin(heading)));
	axis = normalize(float3(axis.x, 0.0f, axis.z) + float3(1e-5f, 0.0f, 0.0f));
	const shrub_wind W = shrub_wind_at(I, prev);
	const float2 tp = prev ? I.tpush_prev : I.tpush;
	const float f = lerp(0.9f, 0.35f, saturate(len / 10.0f));
	const float amp = W.pressure * (0.25f + 0.75f * saturate(W.field.z)) * 0.06f;
	const float across = w * len * (0.5f * dot(tp, axis.xz) + amp * shrub_flut(W.time, f, phase));
	const float nod = w * len * amp * 0.4f * shrub_flut(W.time, f * 1.31f, phase + 0.27f);
	return q + axis * across + float3(0.0f, nod, 0.0f);
}

// A rest position (world) swayed: its limb, then the trunk from its rest height h.
float3	tree_mesh_sway	(float3 q, shrub_inst I, uint limb, float h, bool prev)
{
	return shrub_tree_sway(tree_mesh_limb(q, I, limb, prev), I, h, prev);
}

#endif
