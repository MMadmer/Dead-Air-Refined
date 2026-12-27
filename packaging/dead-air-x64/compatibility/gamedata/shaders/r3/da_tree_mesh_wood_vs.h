#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The trees' SpeedTree models: the wood's vertex shader. The model's triangles under the procedural bark
// (da_shrub_wood.ps, da_shrub_wood_far.ps): the species' tile a whole number of times round each part, its
// upper zone by the height, no junction; moved by its limb and its trunk, a bush's by its axis. SHRUB_SHADOW: the shadow maps', depth only.
// SHRUB_WOOD_FAR: the far bark's, which dithers a tree away over the band it fades into its billboard in.

#define SHRUB_WOOD_NO_MAIN
#include "da_shrub_wood_vs.h"
#include "da_tree_mesh_vs.h"

v2p_shrub_wood	main	(uint vid : SV_VertexID, uint iid : SV_InstanceID TREE_MESH_DRAW)
{
	v2p_shrub_wood O = (v2p_shrub_wood)0;
	tree_mesh_setup(tree_draw);
	const uint2 item = tree_mesh_item(iid);
	const float morph = tree_mesh_morph(item.y), fade = tree_mesh_fade(item.y);
	const shrub_inst I = shrub_inst_load(item.x);
	const tree_mesh_vtx V = tree_mesh_load(tm_mesh.x + vid);
	// The bone's radius (model metres: 0.5 cm x 2^(k/3)).
	const float r = 0.005f * exp2(float((V.flags >> 3) & 31u) / 3.0f);
	float3 at = V.p + V.next * morph;
#ifdef SHRUB_SHADOW
	// (A shadow that fades with the distance grows thin.)
	at -= V.n * (r * (1.0f - fade));
#endif
	const float3 q_rest = shrub_world(I, at);
	const float h_rest = shrub_root_height(I, q_rest);
	float3 q = q_rest, n = normalize(shrub_world_nrm(I, V.n)), t = normalize(shrub_world_dir(I, V.d));
	tree_mesh_move(q, n, t, I, V.w8, h_rest, false);
#ifdef SHRUB_SHADOW
	O.hpos = mul(m_WVP, float4(q, 1.0f));
	return O;
#else
	float3 qp = q;
	[branch] if (shrub_mv_deform(q_rest))
	{
		float3 np = n, tp = t;
		qp = q_rest;
		tree_mesh_move(qp, np, tp, I, V.w8, h_rest, true);
	}
	O.hpos = mul(m_WVP, float4(q, 1.0f));
	O.hpos_cur = mul(m_WVP_nojit, float4(q, 1.0f));
	O.hpos_prev = mul(m_WVP_prev, float4(qp, 1.0f));
	// The bone's order off the trunk; the young twig's skin up to the species' twig radius.
	const uint level = (V.flags >> 1) & 3u;
	const float twig_r = shrub_prof(I.species, 16).w;
	const float twig = I.dead || twig_r <= 0.0f ? 0.0f : 1.0f - smoothstep(0.6f * twig_r, twig_r, r);
	shrub_wood_outputs(O, I, q, n, t, q_rest, 0.0f, 0.0f, r, r, r * I.scale, 1.0f, level, V.ao, 0u, r, tm_b.w, 0.0f, 0.0f,
		twig, q_rest, shrub_join_none());
#ifdef SHRUB_WOOD_FAR
	// (No pixel floor's share: the whole mesh stands, but over its fade - the pixels kept at its square root, the far
	// bark's dither.)
	O.alb_w.w = fade < 1.0f ? fade * fade : 1e4f;
#else
	// The bark by the turn round the part and the tiles that go round its girth, a whole number of them (no seam), as many
	// along it as there are round it; a twig slimmer than a tile wears one round it and the tile's true length along. t is
	// the texture's v, so the side the pixel shader crosses from it is the file's +u (its handedness here).
	const float tile = SHRUB_BARK_TILE * max(shrub_prof(I.species, 14).w, 0.25f);
	const float round_n = 0.01f * exp2(float((V.uv_bits >> 10) & 63u) / 6.0f) * I.scale / tile, tiles = max(round(round_n), 1.0f);
	O.n_u.w = float(V.uv_bits & 1023u) / 1023.0f;
	O.t_v.w = V.uv.y * min(round_n, 1.0f) * tiles;
	O.bark2.zw = tiles;
	O.moss.y = 1.0f;
	O.moss.z = ((V.flags & 1u) != 0u ? 1.0f : -1.0f) * (determinant((float3x3)I.xf) < 0.0f ? -1.0f : 1.0f);
	O.misc.w = 1e4f;
#endif
	return O;
#endif
}
