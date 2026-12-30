#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The trees' and the bushes' SpeedTree models: the foliage's vertex shader. Each leaf of the model is drawn by
// da_shrub_leaf.ps: its season (when it comes out and falls, by its orders, da_trees.cpp build_meshes), its size growing
// about its anchor, its colour, a withered leaf's, a dead tree bare; the texture's layer, mirror and flutter by its
// identity (a hash of its anchor). Every vertex of a leaf moves with its anchor's limb and the trunk, a bush's with the axis
// its anchor sits on; it flutters about its anchor, more toward its tip. Over the band a tree fades into its billboard in, its leaves leave by their own hashes,
// each shrinking into its anchor.
// The foliage is the model's own leaves at every distance, thinned tree by tree (da_trees.cpp kStLeafPx): a tree at z
// wears the first leaves of the model's by their rank, tm_lod.x over its scale squared of them, each grown by
// that scale about its middle - the foliage's area kept, a leaf on the screen about the size of a near one. The last
// leaves a tree wears shrink into their middles over TREE_MESH_THIN_EDGE of the count, so none appears or goes at once;
// a leaf past them is no triangle, told before anything else of it is read.
// SHRUB_SHADOW: the shadow maps' and the rain map's. TREE_MESH_LEAF_FAR: the far levels' (from r__trees_st_far on), with
// no flutter - a leaf moves with its limb and the trunk alone, its motion vector by that sway. TREE_MESH_LEAF_DEPTH: a
// shadow map's foliage drawn depth-only (da_tree_mesh_leaf_depth.vs).
//
// A leaf's record (32 bytes): its anchor (model space), its motion's word (da_tree_mesh_vs.h tree_mesh_move), its rank, fall and light (a byte each), its
// length - its farthest vertex from the anchor, model metres - and its width over its length (half floats), its middle
// off its anchor (half floats) and its identity (16 bits).

#include "da_shrub_leaf_vs.h"
#include "da_tree_mesh_vs.h"

// A leaf's side on the screen over its length: the leaf's square hangs from its base's middle, its farthest corner ~1.1 of
// its side off (px_w is a grown leaf's width on the screen, da_shrub_leaf_vs.h).
#define TREE_MESH_LEAF_SIDE	0.9f
// The share of the leaves a tree wears whole that shrink past them (da_trees.cpp kStThinEdge).
#define TREE_MESH_THIN_EDGE	0.2f

#ifndef TREE_MESH_LEAF_FAR
// A leaf's place: its anchor and its offset (world), fluttered by the wind, then moved with what bears it.
float3	tree_mesh_leaf_at	(shrub_inst I, float3 aw, float3 o, float3 side, float3 mid, float tip, float hash, float amp, float lit,
	uint word, float h, bool prev, inout float3 n, inout float3 t)
{
	const float3 root = float3(I.xf[0].w, I.xf[1].w, I.xf[2].w);
	const float2 fl = shrub_flutter(aw, root, hash, amp, lit, shrub_wind_at(I, prev));
	float sp1, cp1, sr1, cr1;
	sincos(fl.x, sp1, cp1);
	sincos(fl.y, sr1, cr1);
	const float3 of = shrub_rotate(shrub_rotate(o, side, sp1, cp1), mid, sr1, cr1);
	n = shrub_rotate(shrub_rotate(n, side, sp1, cp1), mid, sr1, cr1);
	float3 q = aw + lerp(o, of, tip);
	tree_mesh_move(q, n, t, I, word, h, prev);
	return q;
}
#endif

v2p_shrub_leaf	main	(uint vid : SV_VertexID, uint iid : SV_InstanceID TREE_MESH_DRAW)
{
	v2p_shrub_leaf O = (v2p_shrub_leaf)0;
	tree_mesh_setup(tree_draw);
	const uint2 item = tree_mesh_item(iid);
	const uint v = tm_mesh.x + vid;
	// The thinning: the tree's scale by its z, the leaves it wears whole (the area the shrinking ones keep taken off:
	// a third of theirs) and this leaf's share past them.
	const float thin_u = tm_lod.y * exp(tm_lod.z * tree_mesh_z(item.y));
	const float whole = tm_lod.x / (thin_u * thin_u * (1.0f + TREE_MESH_THIN_EDGE / 3.0f));
	const float order = float(da_tree_mesh_v.Load(v * 32u + 28u) - tm_mesh.z);
	const float thin = saturate((whole * (1.0f + TREE_MESH_THIN_EDGE) - order) / (whole * TREE_MESH_THIN_EDGE));
	if (thin <= 0.0f)
	{
		O.hpos = float4(0.0f, 0.0f, 0.0f, 1.0f);
		return O;
	}
	const float fade = tree_mesh_fade(item.y);
	const shrub_inst I = shrub_inst_load(item.x);
	const tree_mesh_vtx V = tree_mesh_leaf_load(v);
	const uint4 la = DA_LOAD4(da_tree_mesh_leaf, V.w8 * 32u);
	const uint4 lb = DA_LOAD4(da_tree_mesh_leaf, V.w8 * 32u + 16u);
	const float3 anchor = asfloat(la.xyz);
	const uint id = lb.w >> 16;
	const float rank = float(lb.x & 0xFFu) / 255.0f, fall = float((lb.x >> 8) & 0xFFu) / 255.0f, lit = float((lb.x >> 16) & 0xFFu) / 255.0f;
	const uint sp = I.species;
	const float4 K0 = shrub_seas_lead(sp, I.lead);
	const shrub_leaf_fate F = shrub_leaf_fate_of(I, sp, K0, rank, fall, 0.0f);
	// The fade: a leaf of hash h stays while the fade is over 0.9 h, shrinking into its anchor over a tenth of it.
	const float stay = saturate((fade - 0.9f * shrub_u01(shrub_hash(id * 2654435761u ^ (I.seed * 40503u)))) * 10.0f);
	// (A leaf not out yet or fallen, a dead tree's and one gone into the billboard collapse: no triangle.)
	if (I.dead || F.out_k * F.stay_k * stay <= 0.0f)
	{
		O.hpos = float4(0.0f, 0.0f, 0.0f, 1.0f);
		return O;
	}
	const float hash = shrub_u01(shrub_hash(id ^ (I.seed << 16)));
	const float grow = shrub_leaf_grow(F, K0) * stay;
	const float3 aw = shrub_world(I, anchor);
	// The leaf's scale about its middle: the tree's, the preset's, its own share.
	const float sc = max(1.0f, thin_u) * tm_lod.w * thin;
	const float2 shape = shrub_h2(lb.y);
	const float3 mid_m = anchor + float3(shrub_h2(lb.z), f16tof32(lb.w & 0xFFFFu));
#ifdef TREE_MESH_LEAF_DEPTH
	// (Depth-only: the card shrunk about its middle to its texture's coverage of it, its area kept.)
	const float3 o = shrub_world_dir(I, mid_m + (V.p - mid_m) * (sc * sqrt(saturate(shrub_prof(sp, 6).w * tm_card))) - anchor) * grow;
#else
	const float3 o = shrub_world_dir(I, mid_m + (V.p - mid_m) * sc - anchor) * grow;
#endif
	const float h = shrub_root_height(I, aw);
	const float3 n0 = normalize(shrub_world_nrm(I, V.n));
	float3 n = n0;
	const float3 side = normalize(shrub_world_dir(I, V.d));
	float3 tw = side;
#ifdef TREE_MESH_LEAF_FAR
	float3 q = aw + o;
	tree_mesh_move(q, n, tw, I, la.w, h, false);
#else
	const float3 mid = normalize(cross(n, side) + float3(0.0f, 1e-5f, 0.0f));
	const float tip = saturate(1.0f - V.uv.y);
	const float amp = shrub_prof(sp, 0).z;
	const float3 q = tree_mesh_leaf_at(I, aw, o, side, mid, tip, hash, amp, lit, la.w, h, false, n, tw);
#endif
	const uint kind = uint(shrub_prof(sp, 0).w + 0.5f) == SHRUB_LEAF_NEEDLES ? SHRUB_LEAF_NEEDLES : SHRUB_LEAF_SIMPLE;
	const float layer = shrub_leaf_layer(sp, hash);
	// (The texture's +u runs against the file's tangent: a SpeedTree leaf's tangent points toward -u. The look takes the
	// side that the mirror turns into +u, and the mirror that keeps cross(+u, normal) toward the tip.)
	const float mirror = ((V.flags & 1u) != 0u ? -1.0f : 1.0f) * (determinant((float3x3)I.xf) < 0.0f ? -1.0f : 1.0f);
	const float2 uv = float2(V.uv.x, 1.0f - V.uv.y);
	const float leaf_flags = shrub_leaf_flags(kind, mirror, hash);
#ifdef SHRUB_SHADOW
	O.hpos = mul(m_WVP, float4(q, 1.0f));
	O.tex = float4(uv, layer, leaf_flags);
	return O;
#else
	float3 qp = q;
	[branch] if (shrub_mv_deform(aw))
	{
		float3 tp = side;
#ifdef TREE_MESH_LEAF_FAR
		float3 np = n;
		qp = aw + o;
		tree_mesh_move(qp, np, tp, I, la.w, h, true);
#else
		float3 np = n0;
		qp = tree_mesh_leaf_at(I, aw, o, side, mid, tip, hash, amp, lit, la.w, h, true, np, tp);
#endif
	}
	// (The look is flat over a triangle - its first vertex's, da_trees.cpp build_meshes: made for that vertex alone.)
	[branch] if ((V.flags & 2u) != 0u)
	{
		const float3 to_eye = normalize(da_shrub_cam.xyz - q);
		const float view_z = max(dot(q - da_shrub_cam.xyz, da_shrub_fwd.xyz), 0.05f);
		// The leaf's side on the screen: its length at its scale, in the world's metres, grown as it is.
		const float px_w = TREE_MESH_LEAF_SIDE * shape.x * sc * I.scale * grow / max(da_shrub_cam.w * view_z, 1e-5f);
		// The crown's normal: from its middle out, a little up.
		const float3 cw = aw - shrub_world(I, tm_b.xyz);
		const float3 crown = cw / max(length(cw), 1e-3f) + float3(0.0f, 0.3f, 0.0f);
		shrub_leaf_look(O, I, sp, K0, F.rank, F.fall, F.withered, lit, hash, kind, n, -tw * mirror, mirror, crown, to_eye, view_z,
			px_w, layer, 0.0f, uint(leaf_flags + 0.5f), anchor, n0);
	}
	O.hpos = mul(m_WVP, float4(q, 1.0f));
	O.hpos_cur = mul(m_WVP_nojit, float4(q, 1.0f)).xyw;
	O.hpos_prev = mul(m_WVP_prev, float4(qp, 1.0f)).xyw;
	O.pv = mul(m_WV, float4(q, 1.0f)).xyz;
	O.uv = uv;
	return O;
#endif
}
