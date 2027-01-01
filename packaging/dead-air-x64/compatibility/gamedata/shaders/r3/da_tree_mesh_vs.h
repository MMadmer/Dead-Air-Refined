#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The trees' and the bushes' SpeedTree models (docs/dead-air/TREES.md, "SpeedTree models"): a model's mesh drawn
// instanced, a level of detail a draw, each plant a record of the frame's instances (da_shrub_inst) through the draw's
// items. The vertices are the model's (da_trees.cpp pack_vertex), in its own metres, the record's transform the model's
// into the world. Included after da_shrub_wood_vs.h or da_shrub_leaf_vs.h, whose pixel shaders draw them.

#ifndef DA_TREE_MESH_VS_H
#define DA_TREE_MESH_VS_H

#include "da_tree_mesh_bend.h"

// The wood's vertices (36 bytes each) or, in a foliage draw, the foliage's (32 bytes each: tree_mesh_leaf_load).
DA_RAW(da_tree_mesh_v, t7);
DA_RAW(da_tree_mesh_leaf, t8);	// the leaves' records, 32 bytes each (da_tree_mesh_leaf_vs.h)
ByteAddressBuffer	da_tree_mesh_item	: register(t9);	// the draw's items: the record and the word (8 bytes each)

// A single draw's constants: da_tree_mesh - integers' bits: x the draw's first vertex, y its first item, z the model's
// first leaf record, w 0 -; da_tree_mesh_b - xyz the crown's middle (model space), w the model's height (m); the
// foliage's thinning da_tree_mesh_lod (da_trees.cpp Mesh::leaf_levels) - x the leaves a tree wears whole, y and z the
// scale of a tree at z - max(1, y exp(z z)) -, w the preset's growth of every leaf.
uniform float4	da_tree_mesh;
uniform float4	da_tree_mesh_b;
uniform float4	da_tree_mesh_lod;
uniform float4	da_tree_mesh_card;	// x the fourth word of a merged draw's record, below
// A merged draw's (da_trees.cpp draw_plan: da_tree_mesh.w its group's first record + 1): each draw's own record (64
// bytes) - the three integers of da_tree_mesh and the first of its picked pieces + 1 (tree_mesh_picked; 0 none), da_tree_mesh_b, da_tree_mesh_lod, then the inverse of
// a leaf card's mean area in its texture's square (da_tree_mesh_leaf_depth.vs) and three words unused.
DA_RAW(da_tree_mesh_rec, t10);
ByteAddressBuffer	da_tree_mesh_pick	: register(t11);	// the pieces picked for the view (da_tree_mesh_pick.cs), a word each
#define TREE_MESH_DRAW	, [[vk::builtin("DrawIndex")]] uint tree_draw : TREEDRAW

// The draw's constants (tree_mesh_setup: the first thing a vertex shader does).
static uint3	tm_mesh;
static float4	tm_b;
static float4	tm_lod;
static float	tm_card;
static uint		tm_pick;
void	tree_mesh_setup	(uint draw)
{
	const uint first = asuint(da_tree_mesh.w);
	[branch] if (first == 0u)
	{
		tm_mesh = asuint(da_tree_mesh.xyz);
		tm_b = da_tree_mesh_b;
		tm_lod = da_tree_mesh_lod;
		tm_card = da_tree_mesh_card.x;
		tm_pick = 0u;
		return;
	}
	const uint at = (first - 1u + draw) * 64u;
	const uint4 a = DA_LOAD4(da_tree_mesh_rec, at), c = DA_LOAD4(da_tree_mesh_rec, at + 48u);
	tm_mesh = a.xyz;
	tm_pick = a.w;
	tm_b = asfloat(DA_LOAD4(da_tree_mesh_rec, at + 16u));
	tm_lod = asfloat(DA_LOAD4(da_tree_mesh_rec, at + 32u));
	tm_card = asfloat(c.x);
}

// A picked draw's (da_tree_mesh_pick.cs): its vertices are the corners of squares, a square a piece that the view shows - a
// leaf of four vertices or a flower's site. The piece's word (its plant among the draw's, 12 bits | its place in the model,
// 20 bits) makes them the plant's and the model's own; a draw that was not picked keeps both.
#define TREE_MESH_PICK_PIECE	20
void	tree_mesh_picked	(inout uint vid, inout uint iid)
{
	[branch] if (tm_pick == 0u)
		return;
	const uint piece = da_tree_mesh_pick.Load((tm_pick - 1u + (vid >> 2)) * 4u);
	iid = piece >> TREE_MESH_PICK_PIECE;
	vid = (piece & ((1u << TREE_MESH_PICK_PIECE) - 1u)) * 4u + (vid & 3u);
}

struct tree_mesh_vtx
{
	float3	p;
	float3	next;	// the wood's: the next level's place's offset
	float	ao;
	uint	flags;	// 1 the file's binormal mirrored; the wood's: bits 1-2 the bone's order off the trunk, bits 3-7 the
					// radius's code; the foliage's: 2 a triangle's first vertex, 4 a flat leaf on its texture's whole square
	float3	n;
	float3	d;		// the wood's texture's v direction, the foliage's +u
	float2	uv;		// the wood's v: the turns along its part
	uint	uv_bits;	// the wood's: bits 0-9 the turn round its part, 10-15 the part's girth, 1 cm x 2^(k/6)
	uint	w8;		// the wood's motion word (a tree's limb, a bush's axis: tree_mesh_move), the foliage's leaf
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
	V.uv_bits = b.w;
	V.w8 = da_tree_mesh_v.Load(v * 36u + 32u);
	return V;
}

// A foliage vertex (32 bytes): the position, the flags' word (as the wood's word 4: the flags in its top byte), the
// normal, the side, the texture's coordinates and the leaf.
tree_mesh_vtx	tree_mesh_leaf_load	(uint v)
{
	const uint4 a = DA_LOAD4(da_tree_mesh_v, v * 32u), b = DA_LOAD4(da_tree_mesh_v, v * 32u + 16u);
	tree_mesh_vtx V = (tree_mesh_vtx)0;
	V.p = asfloat(a.xyz);
	V.flags = a.w >> 24;
	V.n = shrub_oct(b.x);
	V.d = shrub_oct(b.y);
	V.uv = shrub_h2(b.z);
	V.uv_bits = b.z;
	V.w8 = b.w;
	return V;
}

// The draw's tree iid: its item (x its record, y its word, da_trees.cpp item_word); the word's parts - the wood's morph
// toward the next level (0 .. 1, 8 bits), the foliage's z (0 .. 1, 12 bits) and the fade into the billboard (1 whole ..
// 0 gone, 12 bits).
uint2	tree_mesh_item	(uint iid)
{
	return da_tree_mesh_item.Load2((tm_mesh.y + iid) * 8u);
}
float	tree_mesh_morph	(uint w)	{ return float(w & 0xFFu) / 255.0f; }
float	tree_mesh_z		(uint w)	{ return float((w >> 8) & 0xFFFu) / 4095.0f; }
float	tree_mesh_fade	(uint w)	{ return float(w >> 20) / 4095.0f; }

// The thinning. The scale of a tree's leaves and flowers by its z (1 and under: it wears them all).
float	tree_mesh_scale	(uint w)	{ return tm_lod.y * exp(tm_lod.z * tree_mesh_z(w)); }
// A leaf's share, by its order in the model: 1 of those a tree wears whole (the area the shrinking ones keep taken off: a
// third of theirs), less over the share of the leaves past them that shrink (da_trees.cpp kStThinEdge), 0 past those.
#define TREE_MESH_THIN_EDGE		0.2f
float	tree_mesh_leaf_worn	(float u, float order)
{
	const float whole = tm_lod.x / (u * u * (1.0f + TREE_MESH_THIN_EDGE / 3.0f));
	return saturate((whole * (1.0f + TREE_MESH_THIN_EDGE) - order) / (whole * TREE_MESH_THIN_EDGE));
}
// The same of a flower's site, by its own hash.
#define TREE_BLOOM_THIN_EDGE	0.2f
float	tree_mesh_site_worn	(float u, uint id)
{
	const float whole = 1.0f / (u * u * (1.0f + TREE_BLOOM_THIN_EDGE / 3.0f));
	return u <= 1.0f ? 1.0f
		: saturate((whole * (1.0f + TREE_BLOOM_THIN_EDGE) - shrub_u01(shrub_hash(id ^ 0x9e3779b9u))) / (whole * TREE_BLOOM_THIN_EDGE));
}
// The fade into the billboard: a piece of hash h stays while the fade is over 0.9 h, shrinking over a tenth of it.
float	tree_mesh_stay	(uint w, float h)	{ return saturate((tree_mesh_fade(w) - 0.9f * h) * 10.0f); }
uint	tree_mesh_site_id	(uint w, shrub_inst I)	{ return w ^ (uint(I.seed) * 40503u); }
float	tree_mesh_leaf_hash	(uint id, shrub_inst I)	{ return shrub_u01(shrub_hash(id * 2654435761u ^ (I.seed * 40503u))); }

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

// What sits at a rest position (world) of a plant moved, its normal and its tangent along: a tree's by its limb and then
// the trunk from its rest height h, a bush's by the axis it sits on (da_tree_mesh_bend.h). word: the limb, or the axis
// and the share of its length.
void	tree_mesh_move	(inout float3 q, inout float3 n, inout float3 t, shrub_inst I, uint word, float h, bool prev)
{
	[branch] if (I.tree)
	{
		q = shrub_tree_sway(tree_mesh_limb(q, I, word, prev), I, h, prev, shrub_motors(I, prev));
		return;
	}
	const plant_bend B = plant_bend_of(I, word, prev);
	[branch] if (B.on)
	{
		q = plant_bend_pos(B, q);
		n = plant_bend_dir(B, n);
		t = plant_bend_dir(B, t);
	}
}

#endif
