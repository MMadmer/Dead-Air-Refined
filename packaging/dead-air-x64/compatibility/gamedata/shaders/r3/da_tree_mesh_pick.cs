#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The trees' SpeedTree models, the leaves and the flowers of the view (da_trees.cpp plan_picks, da_veg.cpp mesh_pick;
// docs/dead-air/TREES.md, "The leaves that are seen"). Beside a tree most of its crown is outside the picture, and its leaves'
// vertices are the foliage's cost: each leaf is asked once, before its vertices are, whether the view shows it - worn by its
// plant at all, inside the view's planes, not behind the vegetation stage's depth pyramid. Those that are go into the draw's
// list, a word each (da_tree_mesh_vs.h tree_mesh_picked), and the draws take their count.
// A group: a job - up to PICK_JOB pieces of one plant of a run.

#define SHRUB_SHADOW	// (A leaf's fate, not its look.)
#include "da_shrub_leaf_vs.h"
#include "da_tree_mesh_vs.h"
#define DA_HZB_SLOT t6
#include "da_hzb.h"

// A job (48 bytes): the record of the run's first draw, that draw's place among the pass's, the run's tally (the top bit:
// flowers' sites, not leaves), the plant among the run's; its first piece and their count, two words unused; the model's
// bounding sphere (model space: centre, radius).
ByteAddressBuffer	da_tree_mesh_job	: register(t3);
DA_RAW(da_tree_mesh_site, t16);						// the sites' records (da_tree_mesh_bloom.vs)
RWByteAddressBuffer	da_tree_mesh_out	: register(u0);		// the picked pieces, at their run's place
RWByteAddressBuffer	da_tree_mesh_args	: register(u1);		// the pass's indexed draws (20 bytes each)
RWByteAddressBuffer	da_tree_mesh_tally	: register(u2);		// how many a run has picked

uniform float4	da_tree_cut_planes[6];		// the view's planes (world): out where dot(n, p) + w > r

#define PICK_LANES	64u
#define PICK_DRAW	16384u	// the squares a draw holds at most (da_trees.cpp kPickDraw)
#define CUT_SWAY	1.1f	// da_tree_mesh_cut.cs
// A leaf's and a site's reach about their middles, over the leaf's length and the site's size: the card's corners past the
// square, the flutter, a fruit group's stalk.
#define PICK_LEAF	1.5f
#define PICK_SITE	2.5f

bool	pick_seen	(float3 c, float r)
{
	bool seen = true;
	[unroll] for (uint p = 0u; p < 6u; ++p)
		seen = seen && dot(da_tree_cut_planes[p].xyz, c) + da_tree_cut_planes[p].w <= r;
	return seen && !hzb_sphere_hidden(c, r);
}

// What hangs at a place of the model (off from it, world) within r of it: a tree's by the sway its bounding sphere allows
// for, a bush's where its axis has bent it to - a body parts a bush by more than any margin.
static float	pick_sway;
bool	pick_at	(shrub_inst I, float3 at, float3 off, float r, uint word)
{
	const float3 base = shrub_world(I, at);
	float3 q = base + off, n = float3(0.0f, 1.0f, 0.0f), t = float3(1.0f, 0.0f, 0.0f);
	if (I.tree)
		return pick_seen(q, r + pick_sway);
	tree_mesh_move(q, n, t, I, word, shrub_root_height(I, base), false);
	return pick_seen(q, r);
}

bool	pick_leaf	(shrub_inst I, uint word, float u, float size, float4 K0, uint leaf)
{
	const float worn = tree_mesh_leaf_worn(u, float(leaf));
	if (worn <= 0.0f)
		return false;
	const uint4 a = DA_LOAD4(da_tree_mesh_leaf, (tm_mesh.z + leaf) * 32u), b = DA_LOAD4(da_tree_mesh_leaf, (tm_mesh.z + leaf) * 32u + 16u);
	const shrub_leaf_fate F = shrub_leaf_fate_of(I, I.species, K0, float(b.x & 0xFFu) / 255.0f, float((b.x >> 8) & 0xFFu) / 255.0f, 0.0f);
	const float grow = shrub_leaf_grow(F, K0) * tree_mesh_stay(word, tree_mesh_leaf_hash(b.w >> 16, I));
	if (grow <= 0.0f)
		return false;
	const float3 mid = float3(shrub_h2(b.z), f16tof32(b.w & 0xFFFFu));
	const float r = PICK_LEAF * shrub_h2(b.y).x * size * grow * max(1.0f, u) * tm_lod.w;
	return pick_at(I, asfloat(a.xyz), shrub_world_dir(I, mid) * grow, r, a.w);
}

bool	pick_site	(shrub_inst I, uint word, float u, float size, uint site)
{
	const uint4 a = DA_LOAD4(da_tree_mesh_site, (tm_mesh.z + site) * 32u), b = DA_LOAD4(da_tree_mesh_site, (tm_mesh.z + site) * 32u + 16u);
	const uint id = tree_mesh_site_id(b.w, I);
	if (tree_mesh_site_worn(max(1.0f, u), id) * tree_mesh_stay(word, shrub_u01(shrub_hash(id))) <= 0.0f)
		return false;
	return pick_at(I, asfloat(a.xyz), 0.0f, PICK_SITE * shrub_h2(b.y).x * size * max(1.0f, u), a.w);
}

[numthreads(PICK_LANES, 1, 1)]
void	main	(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex)
{
	const uint4 J = da_tree_mesh_job.Load4(gid.x * 48u);
	const uint2 pieces = da_tree_mesh_job.Load2(gid.x * 48u + 16u);
	const float4 B = asfloat(da_tree_mesh_job.Load4(gid.x * 48u + 32u));
	tree_mesh_setup(J.x);
	const uint draw = J.y, tally = J.z & 0x7FFFFFFFu, plant = J.w;
	const bool sites = (J.z >> 31) != 0u;
	const uint2 item = tree_mesh_item(plant);
	const shrub_inst I = shrub_inst_load(item.x);
	const float3x3 m = (float3x3)I.xf;
	const float size = sqrt(max(max(dot(m._m00_m10_m20, m._m00_m10_m20), dot(m._m01_m11_m21, m._m01_m11_m21)),
		dot(m._m02_m12_m22, m._m02_m12_m22)));
	if (!pick_seen(mul(I.xf, float4(B.xyz, 1.0f)), B.w * size * CUT_SWAY))
		return;
	pick_sway = B.w * size * (CUT_SWAY - 1.0f);
	const float u = tree_mesh_scale(item.y);
	const float4 K0 = shrub_seas_lead(I.species, I.lead);
	for (uint k = pieces.x + lane; k < pieces.x + pieces.y; k += PICK_LANES)
	{
		bool seen;
		[branch] if (sites)
			seen = pick_site(I, item.y, u, size, k);
		else
			seen = pick_leaf(I, item.y, u, size, K0, k);
		const uint n = WaveActiveCountBits(seen);
		[branch] if (n == 0u)
			continue;
		uint at = 0u;
		if (WaveIsFirstLane())
		{
			da_tree_mesh_tally.InterlockedAdd(tally * 4u, n, at);
			// (The wave's squares may fall on two of the run's draws.)
			const uint past = at % PICK_DRAW + n, held = min(past, PICK_DRAW) - at % PICK_DRAW;
			uint before;
			da_tree_mesh_args.InterlockedAdd((draw + at / PICK_DRAW) * 20u, held * 6u, before);
			if (held < n)
				da_tree_mesh_args.InterlockedAdd((draw + at / PICK_DRAW + 1u) * 20u, (n - held) * 6u, before);
		}
		at = WaveReadLaneFirst(at) + WavePrefixCountBits(seen);
		if (seen)
			da_tree_mesh_out.Store((tm_pick - 1u + at) * 4u, (plant << TREE_MESH_PICK_PIECE) | k);
	}
}
