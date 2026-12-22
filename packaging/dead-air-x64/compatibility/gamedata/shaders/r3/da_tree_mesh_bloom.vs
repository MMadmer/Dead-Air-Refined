#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The trees' and the bushes' SpeedTree models: their flowers, fruits and catkins. Each is a site on a leaf's anchor of the model
// (da_trees.cpp build_meshes), so it sits on the twig that bears it and moves with it; what it is on
// the season's day, its look and its size are the shrubs' (da_shrub_bloom.vs, included whole).
// A tree at z wears a share of its sites, 1 over its scale squared of them by their own hashes, each grown by that
// scale - da_tree_mesh_lod: max(1, y exp(z z)) -, so a crown in blossom keeps its cover at every distance. What is
// seen one by one - an apple, a cone, a catkin - grows little and thins out instead.
//
// A site's record (32 bytes): its place (model space), its motion's word, its direction (octahedral), its size (half
// float, metres), its rank among the model's sites (16 bits), the crown's light there (8) and its kind (8: 0 a flower
// and the fruit it sets, 1 a catkin), its identity.

#include "common.h"
#include "da_velocity.h"
#include "da_shrub_common.h"
#include "da_tree_mesh_vs.h"

// The share of the sites a tree wears that shrink past them, and how far the lone ones grow.
#define TREE_BLOOM_THIN_EDGE	0.2f
#define TREE_BLOOM_FRUIT_GROW	1.5f
#define TREE_BLOOM_CATKIN_GROW	2.2f

shrub_vtx	bloom_vertex	(uint vid, uint iid)
{
	shrub_vtx V = (shrub_vtx)0;
	const uint2 item = tree_mesh_item(iid);
	const uint at = (tm_mesh.z + (vid >> 2)) * 32u;
	const uint4 a = DA_LOAD4(da_tree_mesh_leaf, at), b = DA_LOAD4(da_tree_mesh_leaf, at + 16u);
	V.corner = vid & 3u;
	V.I = shrub_inst_load(item.x);
	V.E.p = asfloat(a.xyz);
	V.E.axis = a.w;
	V.E.a = float(b.z & 0xFFFFu) / 65535.0f;
	V.E.w = uint4(b.x, b.y, b.z >> 24, (b.z >> 16) & 0xFFu);
	const uint id = b.w ^ (uint(V.I.seed) * 40503u);
	V.hash = shrub_u01(shrub_hash(id));
	const float u = max(1.0f, tm_lod.y * exp(tm_lod.z * tree_mesh_z(item.y)));
	const float whole = 1.0f / (u * u * (1.0f + TREE_BLOOM_THIN_EDGE / 3.0f));
	const float order = shrub_u01(shrub_hash(id ^ 0x9e3779b9u));
	const float worn = u <= 1.0f ? 1.0f : saturate((whole * (1.0f + TREE_BLOOM_THIN_EDGE) - order) / (whole * TREE_BLOOM_THIN_EDGE));
	const float4 K1 = shrub_seas(V.I.species, 1);
	const bool catkin = (V.E.w.z & 0xFFu) == 1u, lone = K1.z > K1.x && shrub_prof(V.I.species, 3).w < 2.5f;
	// The fade into the billboard, as the leaves' (da_tree_mesh_leaf_vs.h).
	const float stay = saturate((tree_mesh_fade(item.y) - 0.9f * V.hash) * 10.0f);
	V.grow = min(u, catkin ? TREE_BLOOM_CATKIN_GROW : (lone ? TREE_BLOOM_FRUIT_GROW : 1e3f)) * worn * stay;
	V.valid = V.grow > 0.0f;
	return V;
}

void	bloom_sway	(inout float3 q, inout float3 n, inout float3 t, shrub_vtx V, float h, bool prev)
{
	tree_mesh_move(q, n, t, V.I, V.E.axis, h, prev);
}

#define SHRUB_BLOOM_OWN_SITES
#define SHRUB_BLOOM_DRAW	TREE_MESH_DRAW
#define SHRUB_BLOOM_SETUP	tree_mesh_setup(tree_draw);
#include "da_shrub_bloom.vs"
