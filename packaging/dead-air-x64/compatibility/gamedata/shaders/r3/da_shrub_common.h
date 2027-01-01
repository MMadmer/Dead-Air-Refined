#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the vegetation's shaders share (docs/dead-air/TREES.md): the engine's buffers and their layouts (da_veg_internal.h
// mirrors every number here), the frame's instances, the species and season tables, a bush's axes and their turn under
// the wind service's field and motors (da_tree_mesh_bend.cs bends them), a tree's trunk sway on its stock root's
// oscillator, and the shading that the SpeedTree models' wood, leaves and blooms share.
#ifndef DA_SHRUB_COMMON_H
#define DA_SHRUB_COMMON_H

#include "da_season_common.h"
#include "da_material_codes.h"
#include "da_wind_field.h"
#include "da_wind_motors.h"
#include "da_raw_buffer.h"

// ---- Buffers ---------------------------------------------------------------------------------------------
ByteAddressBuffer	da_shrub_axes	: register(t1);	// the bushes' axes, PLANT_AXIS_REC bytes each (da_tree_mesh_bend.h)
DA_RAW(da_shrub_inst, t2);						// the frame's instances, SHRUB_INST_REC bytes each
DA_RAW(da_shrub_tables, t4);					// species and season tables, float4 units
DA_RAW(da_shrub_bend, t5);						// the frame's axis bends, PLANT_BEND_REC bytes each (da_tree_mesh_bend.cs)

#define SHRUB_INST_REC		112

uniform float4	da_shrub_draw;	// x, y and z unused (zero), w the pass (0 the view, 1.. the cascades, 4 the rain's
								// occlusion map: every plant at rest)
uniform float4	da_shrub_chunk0;	// x and z unused (zero), y the wood's QA view (r__dbg_wood, 0 off), w 2: QA, the
								// leaves' pixels discarded at once (r__dbg_trees 65536)
uniform float4	da_shrub_cam;	// xyz camera (world), w metres of a render pixel per metre of view depth
uniform float4	da_shrub_fwd;	// xyz camera forward, w frame & 63
uniform float4	da_shrub_time;	// x time, y previous time, z 1 = motion vectors, w shadow texel (m) of a cascade pass

// The motion vectors take the wind's own motion a frame back (the second bend, sway and flutter) only within this view
// depth: past it a leaf's or a twig's sway is under a tenth of a pixel a frame, and the second pass was a third of the
// vertex shaders' work; the camera's motion stands everywhere.
#define SHRUB_MV_NEAR		15.0f
bool	shrub_mv_deform	(float3 p)	{ return da_shrub_time.z > 0.5f && dot(p - da_shrub_cam.xyz, da_shrub_fwd.xyz) < SHRUB_MV_NEAR; }
uniform float4	da_shrub_sun;	// xyz towards the sun (world), w snow on the branches now (0..1)
// The world's up in view space (the pixel shaders' way to the world: m_V reads zero there in these passes), w 1: the
// billboards' bake.
uniform float4	da_shrub_up;

// ---- Tables ----------------------------------------------------------------------------------------------
// The shrubs' species rows 0..47, the trees' 48..127.
#define SHRUB_SPECIES		128
#define SHRUB_PROF_F4		12
#define SHRUB_SEAS_F4		16
#define SHRUB_T_PROF		0
#define SHRUB_T_SEAS		(SHRUB_SPECIES * SHRUB_PROF_F4)
#define SHRUB_LEAF_LAYERS	256
#define SHRUB_T_CARDS		(SHRUB_T_SEAS + SHRUB_SPECIES * SHRUB_SEAS_F4)

float4	shrub_t4	(uint f4)	{ return asfloat(DA_LOAD4(da_shrub_tables, f4 * 16u)); }

// Species s, row r (da_veg.cpp fill_profile):
//  0 translucency, gloss, flutter amplitude (rad), leaf kind (SHRUB_LEAF_*)
//  1 underside lightness (x the upper colour), underside blue shift, leaf value jitter, leaf hue jitter
//  2 bloom shape (da_veg.cpp bloom_shape: 0 none .. 8 lacecap), petals, fruit shape (fruit_shape: 0 none .. 10
//    aggregate), fruits per bloom
//  3 catkin shape (0 none, 1 hanging, 2 upright), phenology spread between plants (days), twig gloss, how far one
//    plant's crop falls short of the best one's (shrub_fruit_keep: 0 every plant alike .. 0.95 some next to bare)
//  4 autumn mix: share of colour B, its pull to the lit leaves, the colour wave's start at the margin, browning
//    before the fall
//  5 the leaf texture's layers: the first and the last of the species' leaves (a shrub's a and b, a photographed
//    tree's several), the bark texture's layer, the lichen on the old wood (0..1)
//  6 the share of its leaves a sapling keeps withered through the winter (trees: marcescence, young oaks, hornbeam),
//    the share of the bark's relief and detail the young growth keeps, the upper bark's tile size over 6 cm (row 8
//    w's when it has none of its own), the leaf layer's coverage of its square (its leaf's share)
//  7 the bark texture's tint (linear rgb) and its contrast about the tile's mean (a power of the luminance ratio)
//  8 the prickles' or thorns' colour (linear rgb; black: the young twig's), the bark tile's size over 6 cm
//  9 the young growth's flush on its upper, sunlit side (linear rgb) and its share there
// 10 xyz zero; w trees: the radius (m) under which the wood wears the young twig's skin (0 none)
// 11 trees: the upper bark's layer (-1 none), the zone it takes over in (two heights above the root, two radii, or
//    two shares of the tree's height), its mode (0 heights, 1 the wood's age by its radius, 2 shares; 4 more where
//    the upper bark takes the lower's ridges first)
float4	shrub_prof	(uint s, uint r)	{ return shrub_t4(SHRUB_T_PROF + s * SHRUB_PROF_F4 + r); }

// ---- Textures (tools/shrubs/textures: one layer a leaf or a bark) -----------------------------------------
// A leaf layer: u across the leaf (the midrib at 0.5, the widest part spanning the width), v along it (0 the
// petiole's base, 1 the tip), drawn at the species' proportions and stretched to the leaf's length and width.
// A bark layer: a 6 cm tile of the mature bark, u round the stem, v along it, tiling both ways.
Texture2DArray	s_shrub_leaf_d;		// r upper luminance x 0.5, g veins (1 midrib, rachis, a sprig's twig), b transmission, a coverage
Texture2DArray	s_shrub_leaf_n;		// rg the upper side's normal, b gloss, a underside luminance x 0.5
Texture2DArray	s_shrub_bark_d;		// rgb albedo (gamma), a cavity
Texture2DArray	s_shrub_bark_n;		// rg normal, b gloss, a lichen mask
#define SHRUB_BARK_TILE		0.06f

// A leaf's layer: one of the species' leaves a..b (a photographed tree's several, a shrub's a and b) by the leaf's hash.
float	shrub_leaf_layer	(uint s, float h)
{
	const float4 T = shrub_prof(s, 5);
	return T.x + min(floor(frac(h * 5.37f) * (max(T.y - T.x, 0.0f) + 1.0f)), max(T.y - T.x, 0.0f));
}

// Corner c of the card a leaf of a layer is drawn on (da_veg.cpp fill_cards): a near leaf's four, a far one's three, across
// the leaf and along it from its base, in the texture's square.
float2	shrub_leaf_corner	(uint layer, bool distant, uint c)
{
	const float4 two = shrub_t4(SHRUB_T_CARDS + min(layer, SHRUB_LEAF_LAYERS - 1) * 4u + (distant ? 2u : 0u) + (c >> 1));
	return (c & 1u) != 0u ? two.zw : two.xy;
}
// What makes that card as large as the leaf on it, drawn whole about its middle; 0 of a layer without one.
float	shrub_leaf_fits	(uint layer, bool distant)
{
	const float4 last = shrub_t4(SHRUB_T_CARDS + min(layer, SHRUB_LEAF_LAYERS - 1) * 4u + 3u);
	return distant ? last.w : last.z;
}

// A tangent-space normal from a texture's rg (z positive).
float3	shrub_unpack_n	(float2 rg)
{
	const float2 n = rg * 2.0f - 1.0f;
	return float3(n, sqrt(saturate(1.0f - dot(n, n))));
}

// Season keys of species s at the day (da_shrubs.cpp fill_season):
//  0 leaf out (share of the leaves unfolded), leaf growth (the cohort's size), autumn (colour progress of the
//    bush), fallen (share of the leaves down)
//  1 bloom (share open), bloom stage (0 bud .. 1 open .. 2 over), fruit (share set), ripeness (0 .. 1 ripe .. 2
//    shrivelled)
//  2 catkin stage (0 none .. 1 closed .. 2 open .. 3 shed), catkin length (share of full), autumn spread (how
//    much of the colour wave the leaves' order spans), the share of a fruit group's fruits on it (shrub_fruit_keep)
//  3 young leaf, 4 summer leaf, 5 autumn A, 6 autumn B, 7 dead leaf, 8 leaf underside (linear rgb)
//  9 bark, 10 young twig, 11 petals, 12 flower centre, 13 unripe fruit, 14 ripe fruit, 15 catkin; the colours' w 0
//    but 11's, the flower's size, and 13's, the fruit group's (m: a bloom element is the larger of the two,
//    da_shrub_bloom_vs.h draws each at its own), 12's, a floret's size in its flower's, and 14's, a long flower's breadth over
//    its length (0: the shape's own); trees: 3's, 4's and 5's w the leaf out, growth and fallen share of row
//    0 the policy's spring lead ahead (dead_air_x64_trees.ltx young_lead days) while that day has more leaves on - in
//    spring -, else today's (shrub_seas_lead)
float4	shrub_seas	(uint s, uint r)	{ return shrub_t4(SHRUB_T_SEAS + s * SHRUB_SEAS_F4 + r); }

// The share of its fruits a fruit group of bush `seed` carries today: the species' season row (the fruits a
// corymb or a cyme sets of its flowers, then the birds' toll through the winter - a hawthorn's haws are eaten
// by January, a guelder rose's bitter berries stay) times the bush's own crop (one hawthorn laden, the next with
// a few clusters: row 3 w, how far a crop falls short of the best one's).
float	shrub_fruit_keep	(uint sp, uint seed)
{
	const float spread = shrub_prof(sp, 3).w;
	return shrub_seas(sp, 2).w * (1.0f - spread * frac(float(seed) * (7.31f / 65536.0f) + 0.13f));
}

#define SHRUB_LEAF_SIMPLE	0u
#define SHRUB_LEAF_NEEDLES	2u

// A leaf's flags (the leaf shaders' tex.w): its kind (SHRUB_LEAF_*), 8 if mirrored, 16 x its bite (0..15).
float	shrub_leaf_flags	(uint kind, float mirror, float hash)
{
	return float(kind) + (mirror < 0.0f ? 8.0f : 0.0f) + 16.0f * floor(frac(hash * 29.7f) * 16.0f);
}

// Insect bites on a few leaves in ten: one or two scalloped notches eaten from the margin, each leaf its own (the
// textures carry none: the same baked hole on every leaf of a species read as polka dots); the view and the shadow
// maps cut the same notches. uv: the leaf texture's coordinates, layer: its layer.
void	shrub_leaf_bite	(float2 uv, uint flags, float layer)
{
	const uint bite = flags >> 4;
	[branch] if (bite < 3u && (flags & 7u) != SHRUB_LEAF_NEEDLES)
	{
		const float bh = frac(float(bite) * 0.618f + layer * 0.137f);
		const float2 c0 = float2((bite & 1u) != 0u ? 0.07f : 0.93f, 0.3f + 0.5f * bh);
		const float2 c1 = c0 + float2((bite & 1u) != 0u ? -0.03f : 0.03f, 0.06f + 0.05f * bh);
		// (A circle on the leaf is an ellipse in its square: the square is about twice as long as wide.)
		const float2 k = float2(1.0f, 2.0f);
		const float r0 = 0.15f + 0.06f * bh, r1 = bite == 0u ? 0.12f : 0.0f;
		clip(min(length((uv - c0) * k) - r0, length((uv - c1) * k) - r1));
	}
}

// The self-shadowing the far shadow maps lose (the near cascade's own leaves end some fifteen metres out): an element
// darkens by its own shade inside the crown (its sky visibility, which goes with the sun it gets) as the bush leaves
// the near cascade - measured at 10 and 40 m, the same bushes read up to two fifths lighter far away, a tenth with
// this. light: the element's sky visibility, dist: its view depth (m).
float	shrub_far_shade	(float light, float dist)
{
	return lerp(1.0f, lerp(0.5f, 1.0f, saturate(light)), smoothstep(14.0f, 22.0f, dist));
}


// ---- Hashes and packing ----------------------------------------------------------------------------------
uint	shrub_hash	(uint x)
{
	x ^= x >> 16; x *= 0x7feb352du;
	x ^= x >> 15; x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}
float	shrub_u01	(uint x)	{ return float(x >> 8) * (1.0f / 16777216.0f); }
// A smooth value noise of a point (0..1): its lattice cell's eight corners hashed, blended by the smoothstep.
float	shrub_noise3	(float3 p)
{
	const float3 i = floor(p), f = p - i, u = f * f * (3.0f - 2.0f * f);
	const uint3 c = asuint(int3(i));
	const uint x0 = c.x * 73856093u, x1 = x0 + 73856093u, y0 = c.y * 19349663u, y1 = y0 + 19349663u;
	const uint z0 = c.z * 83492791u, z1 = z0 + 83492791u;
	const float4 lo = float4(shrub_hash(x0 ^ y0 ^ z0), shrub_hash(x1 ^ y0 ^ z0), shrub_hash(x0 ^ y1 ^ z0), shrub_hash(x1 ^ y1 ^ z0));
	const float4 hi = float4(shrub_hash(x0 ^ y0 ^ z1), shrub_hash(x1 ^ y0 ^ z1), shrub_hash(x0 ^ y1 ^ z1), shrub_hash(x1 ^ y1 ^ z1));
	const float4 m = lerp(lo, hi, u.z) * (1.0f / 4294967296.0f);
	const float2 e = lerp(m.xz, m.yw, u.x);
	return lerp(e.x, e.y, u.y);
}

// A zoned tree's boundary run at a point (the bark's rest position, pr; kt: its tongues' frequency by the species' tile):
// tongues a tile and more across, three times as tall, over a swell a metre and more across - the near bark's
// (da_shrub_wood.ps) and the far wood's (da_shrub_wood_far.ps) alike.
float	shrub_zone_run	(float3 pr, float kt)
{
	const float3 f1 = float3(3.0f * kt, 1.0f * kt, 3.0f * kt), f2 = float3(8.0f * kt, 2.6f * kt, 8.0f * kt);
	return saturate((shrub_noise3(pr * float3(0.8f, 0.3f, 0.8f) + 5.0f) * 0.4f + shrub_noise3(pr * f1) * 0.4f
		+ shrub_noise3(pr * f2 + 17.0f) * 0.2f - 0.5f) * 2.2f + 0.5f);
}
float2	shrub_h2	(uint v)	{ return float2(f16tof32(v & 0xFFFFu), f16tof32(v >> 16)); }
float2	shrub_sn2	(uint v)
{
	const int2 q = int2(asint(v << 16) >> 16, asint(v) >> 16);
	return float2(q) / 32767.0f;
}
// A unit vector from its octahedral snorm16 pair (y up).
float3	shrub_oct	(uint v)
{
	const float2 e = shrub_sn2(v);
	float3 n = float3(e.x, 1.0f - abs(e.x) - abs(e.y), e.y);
	if (n.y < 0.0f)
		n.xz = (1.0f - abs(n.zx)) * float2(n.x >= 0.0f ? 1.0f : -1.0f, n.z >= 0.0f ? 1.0f : -1.0f);
	return normalize(n);
}

// ---- Records ---------------------------------------------------------------------------------------------
// A bush's axis as da_tree_mesh_bend.cs plant_axis reads it (PLANT_AXIS_REC bytes, da_tree_mesh_bend.h).
struct shrub_axis
{
	float3	base;
	uint	parent;
	uint	level;
	float3	dir;
	float	len;
	float	attach;
	float	flex;
	float	freq;
	float	r;
	float	phase;
};

// A site of a model's blooms as da_tree_mesh_bloom.vs bloom_vertex fills it for da_shrub_bloom_vs.h: p its place (model
// space), axis its motion's word (da_tree_mesh_vs.h tree_mesh_move), a its rank; w x its direction (oct), y its size
// (f16, the low half), z its kind (0 a flower and its fruit, 1 a catkin), w the crown's light there (8 bits); b unused.
struct shrub_elem
{
	float3	p;
	uint	axis;
	float	a, b;
	uint4	w;
};

// An instance (SHRUB_INST_REC, 112 bytes): rows 0..2 of the template-to-world 3x4 transform; then x species (8) |
// flags (8: 1 dead, 2 a tree, 4 a Red Forest pine's dead rust-red needles kept all year) | phenology offset (8,
// signed: a share of the species' spread) | a young tree's spring lead (8: its share of the policy's), y the
// template's first axis, z hemi (8) | sun (8) | a tree's ground at its trunk over its root (16, signed cm), w the element
// sizes' scale (f16) | seed (16); then the wind at its root (heading, push) now and a frame back (f16 pairs); then a
// tree's trunk sway on its stock root's oscillator (da_trees.cpp record_tail): x the downwind push per metre now, y a
// frame back (f16 pairs), z the tree's height above its root | the top of its wood on the collision (f16), w the
// template's first aux slot
// (24) | its youth (8); then x the plant's first record in the frame's axis bends (da_tree_mesh_bend.cs, all ones
// none), y its template's axes, z how many
// levels of them turn (da_tree_mesh_bend.h), w (a tree) the wind motors that reach it: bits 0-7 this frame's
// rows, 8-15 the previous frame's (da_veg.cpp motor_mask), 16 and 17 the field of the local sources now and then
// (da_wind_local_reaches).
struct shrub_inst
{
	float3x4	xf;
	uint		species;
	bool		dead;
	bool		tree;
	bool		red;		// a Red Forest pine: its dead needles on all year in the dead colour
	float		pheno;		// the plant's phenology offset (share of the season keys' order)
	float		lead;		// a young tree's spring lead (0 .. 1 of the trees' policy's: shrub_seas_lead)
	float		youth;		// a tree's youth (1 a sapling .. 0 an old tree: its height in the policy's young range)
	uint		axis0;
	float		hemi, sun;
	float		ground;		// a tree's ground at its trunk over its root (m): its bark's zones count from it
	float		scale;
	uint		seed;
	// The wind at its root (da_veg.cpp frame_record, da_wind_core.h's maths): the local heading, the pressure and the
	// gust lean, now and a frame back.
	float2		wdir, wdir_prev;
	float2		push, push_prev;
	// A tree's trunk sway (shrub_tree_sway): the push per metre of height now and a frame back, its height, the top of
	// its wood on the collision, its first aux slot.
	float2		tpush, tpush_prev;
	float		tree_h, climb_top;
	uint		aux0;
	uint		axis_bend;
	uint		axis_count;
	uint		motors;
};

shrub_inst	shrub_inst_load	(uint index)
{
	shrub_inst I;
	const uint base = index * SHRUB_INST_REC;
	I.xf = float3x4(asfloat(DA_LOAD4(da_shrub_inst, base)), asfloat(DA_LOAD4(da_shrub_inst, base + 16u)),
		asfloat(DA_LOAD4(da_shrub_inst, base + 32u)));
	const uint4 m = DA_LOAD4(da_shrub_inst, base + 48u);
	I.species = m.x & 0xFFu;
	I.dead = ((m.x >> 8) & 1u) != 0u;
	I.tree = ((m.x >> 8) & 2u) != 0u;
	I.red = ((m.x >> 8) & 4u) != 0u;
	I.pheno = float(asint(m.x << 8) >> 24) / 127.0f;
	I.lead = float(m.x >> 24) / 255.0f;
	I.axis0 = m.y;
	I.hemi = float(m.z & 0xFFu) / 255.0f;
	I.sun = float((m.z >> 8) & 0xFFu) / 255.0f;
	I.ground = float(asint(m.z) >> 16) * 0.01f;
	I.scale = f16tof32(m.w & 0xFFFFu);
	I.seed = m.w >> 16;
	const uint4 w = DA_LOAD4(da_shrub_inst, base + 64u);
	I.wdir = shrub_h2(w.x);
	I.push = shrub_h2(w.y);
	I.wdir_prev = shrub_h2(w.z);
	I.push_prev = shrub_h2(w.w);
	const uint4 t = DA_LOAD4(da_shrub_inst, base + 80u);
	I.tpush = shrub_h2(t.x);
	I.tpush_prev = shrub_h2(t.y);
	const float2 hc = shrub_h2(t.z);
	I.tree_h = hc.x; I.climb_top = hc.y;
	I.aux0 = t.w & 0xFFFFFFu;
	I.youth = float(t.w >> 24) / 255.0f;
	const uint4 ab = DA_LOAD4(da_shrub_inst, base + 96u);
	I.axis_bend = ab.x;
	I.axis_count = ab.y;
	I.motors = ab.w;
	return I;
}

// The plant's place in the season as a share of the season keys' order: its own few days early or late (the species'
// spread between plants).
float	shrub_early	(shrub_inst I, uint sp)	{ return I.pheno * shrub_prof(sp, 3).y * (1.0f / 120.0f); }
// The species' season row 0 as a young tree has it (lead: its share of the policy's spring lead): its buds break and
// its leaves grow ahead of the old trees' (the phenological escape of the understorey saplings); autumn keeps the old
// trees' dates (the table's lead state is today's then).
float4	shrub_seas_lead	(uint sp, float lead)
{
	const float4 K0 = shrub_seas(sp, 0);
	[branch] if (lead <= 0.0f)
		return K0;
	return float4(lerp(K0.x, shrub_seas(sp, 3).w, lead), lerp(K0.y, shrub_seas(sp, 4).w, lead), K0.z,
		lerp(K0.w, shrub_seas(sp, 5).w, lead));
}
// The share of a tree's leaves that hang on withered through the winter (marcescence): its species' on a sapling, a
// twelfth of it on an old tree.
float	shrub_marcescent	(shrub_inst I, uint sp)	{ return I.tree ? shrub_prof(sp, 6).x * lerp(0.08f, 1.0f, I.youth) : 0.0f; }
// A leaf's constants to its pixels (da_shrub_leaf_vs.h, da_shrub_leaf_ps.h): four 8-bit values, the colour's three at
// half scale (a lit, snowed leaf's albedo in the G-buffer's encoding runs a little over one).
uint	shrub_leaf_u8x4	(float3 rgb, float w)
{
	const uint4 q = uint4(round(saturate(float4(rgb * 0.5f, w)) * 255.0f));
	return q.x | (q.y << 8) | (q.z << 16) | (q.w << 24);
}
float4	shrub_leaf_u8x4_f	(uint v)
{
	return float4(float3(v & 0xFFu, (v >> 8) & 0xFFu, (v >> 16) & 0xFFu) * (2.0f / 255.0f), float(v >> 24) * (1.0f / 255.0f));
}

float3	shrub_world	(shrub_inst I, float3 p)	{ return mul(I.xf, float4(p, 1.0f)); }
float3	shrub_world_dir	(shrub_inst I, float3 d)	{ return mul((float3x3)I.xf, d); }
// A normal into the world: a tree's transform scales unevenly (the stock placement's), so its normals go through the
// inverse transpose (the cofactors of the 3x3, its determinant's sign kept); a shrub's as its directions.
float3	shrub_world_nrm	(shrub_inst I, float3 n)
{
	[branch] if (!I.tree)
		return mul((float3x3)I.xf, n);
	const float3 r0 = I.xf[0].xyz, r1 = I.xf[1].xyz, r2 = I.xf[2].xyz;
	const float3 c0 = cross(r1, r2), c1 = cross(r2, r0), c2 = cross(r0, r1);
	return float3(dot(c0, n), dot(c1, n), dot(c2, n)) * (dot(r0, c0) < 0.0f ? -1.0f : 1.0f);
}

// ---- The element of a vertex -------------------------------------------------------------------------------
// A site's vertex as da_tree_mesh_bloom.vs bloom_vertex makes it for da_shrub_bloom_vs.h.
struct shrub_vtx
{
	bool		valid;
	uint		corner;		// vertex of the element
	uint		index;		// unused
	shrub_elem	E;
	shrub_inst	I;
	float		keep;		// unused
	float		grow;		// size factor: the thinning's growth, its edge's and the fade's shrink
	float		thin;		// unused
	float		hash;
	uint		slot;		// unused
};

// ---- Wind ------------------------------------------------------------------------------------------------
// The bend of a point attached to axis `a` at arclength s (template space p), in world space. Every axis of the
// chain (shoot, twig, branch, stem) turns rigidly about its base by its own angle at the attachment of the next
// one in (Pivot Painter's scheme): a cantilever's deflection at a share u of its length is about its tip angle
// times sqrt(u) seen from the base. The angle is the axis's flex times the wind's pressure: the field's strength
// and gust tongue at the bush's root, a static downwind lean and the da_sway waveform at the axis's own natural
// frequency and phase, the gust lean on top; the motors (bodies, shots, blasts) push each axis from its base,
// the lever its length. Applied from the innermost axis out, each about its rest base, the chain composes like a
// skeleton; the normal and the tangent of the point turn with it.
struct shrub_wind
{
	float2	dir;		// local downwind heading (world xz)
	float	pressure;	// the field's strength x the gust tongue (0 .. ~1.6)
	float	lean;		// gust lean 0..1
	float	time;
	float4	field;
	bool	prev;
	bool	motors;
};

// The wind of bush I now or a frame back: its root's field from its record (the CPU evaluates the gust field once a
// bush, da_shrubs.cpp frame_record), the strength, the clock and the motors from the frame's constants.
shrub_wind	shrub_wind_at	(shrub_inst I, bool prev)
{
	shrub_wind W;
	W.field = prev ? da_wind_field_prev : da_wind_field;
	W.prev = prev;
	W.time = prev ? da_shrub_time.y : da_shrub_time.x;
	W.dir = prev ? I.wdir_prev : I.wdir;
	const float2 push = prev ? I.push_prev : I.push;
	W.pressure = push.x;
	W.lean = push.y;
	W.motors = da_wm_any(prev);
	return W;
}

float3	shrub_rotate	(float3 v, float3 k, float s, float c)
{
	return v * c + cross(k, v) * s + k * (dot(k, v) * (1.0f - c));
}

// ---- Oscillators -----------------------------------------------------------------------------------------
// The clock (da_shrub_time.xy) is the frame times summed in double and wrapped at 64 s: a float count of seconds
// since the start keeps whole milliseconds only after a couple of hours, and every leaf and twig would then step
// instead of move. A frequency is held to a whole number of cycles per 64 s, so the wrap turns over seamlessly.
float	shrub_fq	(float f)	{ return round(f * 64.0f) * (1.0f / 64.0f); }

// da_flutter (da_wind_core.h) the same way.
float	shrub_flut	(float t, float f, float p)
{
	const float a = shrub_fq(f), b = shrub_fq(f * 1.618f);
	return 0.60f * sin(6.2831853f * (a * t + p)) + 0.40f * sin(6.2831853f * (b * t + 1.618f * p) + 0.9f);
}

// A leaf's flutter (pitch and roll about its petiole, radians). The wind runs through a crown in eddies carried
// downwind (frozen turbulence): the leaves within one beat in step and its strength swells and fades as it passes,
// so the wind is seen running through the bush and its shadow shifts in patches - leaves each on a random phase
// boiled into flickering sun flecks. A leaf beats at its own frequency, phased by a field of about a hand's span
// round the bush's root (neighbours keep step) and by the time the wind takes to reach it; the eddies' strength is
// a pair of waves about two metres long crossing the crown, carried with it; the sheltered inner leaves move least.
// Analytic waves, not lattice noise: the leaves' vertex shader runs this twice for every vertex (this frame and the
// last). p: the leaf's petiole (world); amp: the species' flutter (rad); light: the leaf's exposure.
float2	shrub_flutter	(float3 p, float3 root, float hash, float amp, float light, shrub_wind W)
{
	const float3 r = p - root;
	const float strength = saturate(W.field.z);
	// The eddies ride downwind at the wind's speed (m/s).
	const float speed = 1.5f + 4.0f * strength;
	const float t = W.time - dot(r.xz, W.dir) / speed;
	const float2 xz = float2(r.x + 0.6f * r.y, r.z - 0.4f * r.y);
	const float e1 = sin(dot(xz, float2(3.1f, 1.7f)) - 6.2831853f * shrub_fq(0.37f) * t);
	const float e2 = sin(dot(xz, float2(-1.3f, 2.9f)) - 6.2831853f * shrub_fq(0.53f) * t + 1.9f);
	const float eddy = saturate(0.5f + 0.3f * (e1 + e2));
	const float ph = 0.25f * (sin(dot(xz, float2(7.3f, 4.1f)) + 5.3f * r.y) + sin(dot(xz, float2(-4.7f, 6.9f)) - 3.7f * r.y))
		+ hash * 0.15f;
	const float f = lerp(1.8f, 3.4f, hash);
	const float a = amp * W.pressure * (0.4f + 0.6f * strength) * (0.3f + 0.9f * eddy) * lerp(0.45f, 1.0f, light);
	return float2(a * shrub_flut(t, f, ph), 0.7f * a * shrub_flut(t, f * 1.37f, ph + 0.31f));
}

// Quaternions (xyz, w) for the composed bends.
float4	shrub_qmul	(float4 a, float4 b)	{ return float4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz)); }
float3	shrub_qrot	(float4 q, float3 v)
{
	const float3 t = 2.0f * cross(q.xyz, v);
	return v + q.w * t + cross(q.xyz, t);
}
// A unit vector as its octahedral snorm16 pair (the inverse of shrub_oct).
uint	shrub_oct_pack	(float3 n)
{
	const float l1 = abs(n.x) + abs(n.y) + abs(n.z);
	float2 p = l1 > 0.0f ? n.xz / l1 : float2(0.0f, 0.0f);
	if (n.y < 0.0f)
		p = (1.0f - abs(p.yx)) * float2(p.x >= 0.0f ? 1.0f : -1.0f, p.y >= 0.0f ? 1.0f : -1.0f);
	const int2 q = int2(round(clamp(p, -1.0f, 1.0f) * 32767.0f));
	return (uint(q.x) & 0xFFFFu) | (uint(q.y) << 16);
}

// One axis's turn under the wind and the motors: its base (world), the axis it turns about and its tip angle (0:
// none); a point at a share u of the axis turns by A sqrt(u) about the base (a cantilever's deflection seen from its
// base).
void	shrub_axis_turn_of	(shrub_axis X, shrub_inst I, shrub_wind W, out float3 base, out float3 k, out float A)
{
	base = shrub_world(I, X.base);
	k = float3(0.0f, 1.0f, 0.0f);
	A = 0.0f;
	const float3 dirw = normalize(shrub_world_dir(I, X.dir));
	const float lenw = X.len * I.scale;
	// The wind's push at the tip (travel per metre of length): the mean lean plus the gust passing the axis's base
	// now (da_wind_turb: the eddies ride through the crown, a stem and its shoots bow together and in turn), and a
	// little ring at the axis's own frequency while a gust shakes it - more for a stem, a few hundredths for a twig,
	// each bush on its own phase. (A harmonic sway as the whole motion swung every twig back and forth three to
	// fourteen times a second in any breeze: the crowns twitched.)
	const float mean = 0.45f + 0.35f * saturate(W.field.z);
	const float gust = da_wind_turb(base.x, base.z, W.field.x, W.field.y, 0.0f);
	// Each plant rings up to a fifth faster than its species' axis, as Ghost of Tsushima varies a tree preset's speed
	// per instance: two bushes of a kind side by side drifted in and out of step at one frequency.
	const float f_inst = shrub_fq(X.freq * (1.0f + 0.2f * frac(float(I.seed) * (3.17f / 65536.0f) + 0.41f)));
	const float ring = 0.1f * (0.35f + 0.65f * abs(gust)) * rsqrt(max(X.freq, 0.5f)) *
		sin(6.2831853f * (f_inst * W.time + X.phase + float(I.seed) * (1.0f / 65536.0f)));
	const float sway = mean + (1.0f - mean) * gust + ring;
	float2 push = W.dir * (X.flex * W.pressure * (sway + 0.5f * W.lean));
	// (A rigid axis - a prickle, a dead stub - rides its wood: no motor turns it.)
	[branch] if (W.motors && X.flex > 0.0f)
	{
		float press_w;
		push += da_wind_motors_bend_ex(base, lenw, W.prev, press_w) * (0.6f / max(lenw, 0.1f));
#ifdef DA_WM_BODY_PRESS
		push += da_wind_motors_body_push(base, dirw, lenw, W.prev);
#endif
	}
	const float tip = length(push);
	[branch] if (tip < 1e-4f)
		return;
	// A soft limit on the tip angle (about 35 degrees), as much as the axis lies across the wind: one already pointing
	// downwind has little to turn by, and none turns past the wind's heading. (Turned the full angle whatever its
	// heading, a limb along the wind swung past it and one against it pitched up or down by fifty degrees.)
	const float3 w3 = float3(push.x, 0.0f, push.y) / tip;
	k = cross(dirw, w3);
	const float kl = length(k);
	A = min(0.6f * tanh(tip / 0.6f) * kl, acos(clamp(dot(dirw, w3), -1.0f, 1.0f)));
	k = kl > 1e-4f ? k / kl : float3(-w3.z, 0.0f, w3.x);
}

// The total turn a chain of axes may add to a point (about 35 degrees): each limb's own soft limit summed over a
// grafted tree's six levels put the twig tips at impossible angles in a storm.
static const float SHRUB_CHAIN_TURN = 0.6f;

// A tree's trunk sway (docs/dead-air/TREES.md): the stock tree's bend (da_tree_bend.h) on its root's oscillator - the
// downwind push per metre that the CPU takes from FTreeVisual's wind state (da_trees.cpp record_tail) times the
// point's height and its share of the tree's (the stock trunk's profile), the tree rule's motors, the stock soft cap at
// half the height and the drop that keeps the length. While the player may be in the tree, its wood on the collision
// is held to a few centimetres (the collision does not move: a climber's handholds), the wood above it swaying on
// from there. h: the point's rest height above the root (world), q: its bent position; the same in every pass.
// motors: what of that frame's wind motors may reach the tree (da_wind_motors.h, da_tree_motors_bend_masked).
uint	shrub_motors	(shrub_inst I, bool prev)
{
	return prev ? ((I.motors >> 8) & 0xFFu) | ((I.motors >> 9) & da_wm_field_bit) : (I.motors & 0xFFu) | ((I.motors >> 8) & da_wm_field_bit);
}
float3	shrub_tree_sway	(float3 q, shrub_inst I, float h, bool prev, uint motors)
{
	[branch] if (da_shrub_draw.w > 3.5f)
		return q;
	const float2 push = prev ? I.tpush_prev : I.tpush;
	const float H = max(I.tree_h, 1.0f);
	const float hh = max(h, 0.0f);
	float2 d = push * (hh * saturate(hh / H));
	// The wood on the collision holds still only while the player may be on it - the camera within a few metres of the
	// trunk and up off the ground there; seen from the ground the tree sways whole. (Held always, a tree whose collision
	// reaches most of its height stood still in a gale.)
	const float3 root = float3(I.xf[0].w, I.xf[1].w, I.xf[2].w);
	const float climber = (1.0f - smoothstep(4.0f, 8.0f, length(da_shrub_cam.xz - root.xz))) * smoothstep(2.2f, 3.0f, da_shrub_cam.y - root.y);
	[branch] if (I.climb_top > 0.0f && climber > 0.0f)
	{
		const float hc = min(hh, I.climb_top);
		const float2 dc = push * (hc * saturate(hc / H));
		const float wind_k = saturate(prev ? da_wind_field_prev.z : da_wind_field.z);
		const float cap = 0.03f * (1.0f + 4.0f * wind_k * wind_k);
		const float lc = length(dc);
		d += ((lc > 1e-4f ? dc * (cap * tanh(lc / cap) / lc) : dc) - dc) * climber;
	}
	[branch] if (motors != 0u && da_wm_any(prev))
		d += da_tree_motors_bend_masked(q, root, hh, H, saturate(hh / H), prev, motors);
	const float len = length(d);
	const float lim = max(hh * da_trunk_bend_share(H), 1e-3f);
	[branch] if (len > 0.001f)
		d *= lim * tanh(len / lim) / len;
	const float drop = hh - sqrt(max(hh * hh - dot(d, d), 0.0f));
	return q + float3(d.x, -drop, d.y);
}
// How far that takes a tree's point h above its root at the most, for what is cut before it is moved. None of a bush.
float	shrub_tree_reach	(shrub_inst I, float h)
{
	const float H = max(I.tree_h, 1.0f), hh = max(h, 0.0f);
	const float lim = max(hh * da_trunk_bend_share(H), 1e-3f), len = length(I.tpush) * hh * saturate(hh / H);
	return !I.tree ? 0.0f : shrub_motors(I, false) != 0u && da_wm_any(false) ? lim : lim * tanh(len / lim);
}
float3	shrub_tree_sway	(float3 q, shrub_inst I, float h, bool prev)	{ return shrub_tree_sway(q, I, h, prev, da_wm_all_bits); }

// The height of a world point above the instance's root (a tree's trunk sway).
float	shrub_root_height	(shrub_inst I, float3 p)	{ return p.y - I.xf[1].w; }

// ---- Shared shading --------------------------------------------------------------------------------------
// The G-buffer holds albedo the way the stock textures store it (sRGB-encoded); the keys are linear.
float3	shrub_to_albedo	(float3 linear_rgb)	{ return pow(max(linear_rgb, 0.0f), 1.0f / 2.2f); }

// The sky light a leaf's face takes (the G-buffer's hemi; hmodel's sky term does not look at the normal): a face
// turned down sees the ground under the crown, in the crown's own shade, some three tenths of the sky an upward face
// sees. Lit by the whole sky, a white poplar's felted undersides - all a crown shows from below - read white over
// every tree of it.
float	shrub_face_hemi	(float hemi, float3 n_view)
{
	return hemi * lerp(1.0f, 0.3f, saturate(-dot(n_view, da_shrub_up.xyz)));
}

// The light inside a crown (x, the G-buffer's occlusion): the sky an element sees past the leaves (the model's
// ambient occlusion, with every leaf on and grown), the crown thinned to the leaf area on now (its optical depth
// goes with its leaf area: the visibility to the power of the share of the leaves out, grown and not fallen; a bare
// or dead bush's wood sees the whole sky), over the light the leaves scatter onto each other. That floor goes with
// the leaves' albedo (a pale or a yellow crown is lighter inside), and the scattered light went through and off
// leaves: it is their colour, so its share of the element's light takes some of the leaf colour's chroma once more
// at the same luminance (yzw, the albedo's factor) - a crown's inside is a deep green, not the sky's grey-blue
// dimmed. The leaves alone under-shade a crown: its twigs and branches and the clumping round the shoots take a
// fifth more (calibrated against a pack of summer photos of bushes next to their meadows: a crown's median pixel a
// quarter of its lit leaves, two fifths of the meadow's).
float4	shrub_crown_light	(float vis, uint s, bool dead, float3 leaf)
{
	const float3 LUMW = float3(0.2126f, 0.7152f, 0.0722f);
	const float4 K0 = shrub_seas(s, 0);
	const float grown = saturate(K0.y);
	const float on = dead ? 0.0f : saturate(K0.x) * (1.0f - saturate(K0.w)) * grown * grown;
	const float sky = pow(max(vis, 1e-3f), on * 1.2f);
	const float y = max(dot(leaf, LUMW), 1e-4f);
	const float floor_k = 0.13f * clamp(y / 0.06f, 0.7f, 2.0f);
	const float ao = lerp(floor_k, 1.0f, sky);
	const float share = floor_k * (1.0f - sky) / ao;
	// Half the leaf's chroma again (the scattered light is partly the sky's that came straight through the gaps), at
	// most doubling a channel, at the albedo's luminance: with all of it a crown's shade was half again as saturated
	// as the photos' bushes'.
	const float3 tint = min(leaf / y, 2.0f);
	const float3 f = lerp(float3(1.0f, 1.0f, 1.0f), tint, 0.5f * share);
	return float4(ao, f * min(y / max(dot(leaf * f, LUMW), 1e-4f), 4.0f));
}

// Translucency only where the light comes through (da_grass_shape.h, grass_translucency).
float	shrub_translucency	(float tr, float3 to_cam)
{
	return lerp(DA_FOLIAGE_TR_MIN, tr, smoothstep(-0.15f, 0.55f, dot(-to_cam, da_shrub_sun.xyz)));
}

// Where the snow lies on the leaves: in clumps, whole on the ones it takes and none on the rest, so that a branch reads as
// white caps over dark needles (an even wash turned a conifer to beige cotton). The clump's draw (0..1) at a leaf's place m
// at rest in its model - the billboards' bake takes the same leaves -, in cells of SHRUB_SNOW_CLUMP metres whose borders
// each leaf's own place frays.
#define SHRUB_SNOW_CLUMP	0.3f
float	shrub_snow_draw	(float3 m)
{
	const uint3 b = asuint(m);
	const uint h = shrub_hash(b.x * 0x8da6b343u ^ b.y * 0xd8163841u ^ b.z * 0xcb1ab31fu);
	const float3 fray = float3(h & 0x3FFu, (h >> 10) & 0x3FFu, (h >> 20) & 0x3FFu) * (1.0f / 1023.0f) - 0.5f;
	const uint3 c = asuint(int3(floor(m * (1.0f / SHRUB_SNOW_CLUMP) + 0.6f * fray)));
	return shrub_u01(shrub_hash(c.x * 0x8da6b343u ^ c.y * 0xd8163841u ^ c.z * 0xcb1ab31fu ^ 0x9e3779b9u));
}

// The snow's share of a leaf whose clump drew `draw`, where `chance` of the snow lies: over the draws its mean is the
// chance itself, whatever the ramp between the two.
float	shrub_snow_cap	(float chance, float draw)
{
	const float ramp = max(0.4f * min(chance, 1.0f - chance), 1e-4f);
	return chance > 0.0f ? saturate((chance - draw) / ramp + 0.5f) : 0.0f;
}

// The live greens: a little of the blade grass's extra chroma (the weathers' warm light and the colour grade take a
// quarter of a green's saturation), at the same luminance; not its push toward blue-green - a meadow mixes its greens
// with yellowing blades, straw and seed heads, a crown is one solid mass of its green, and with the push and all of
// the chroma on top of the photos' it read acid against the meadow, then cool and frosted on its sunlit top.
float3	shrub_live_green	(float3 c)
{
	const float y = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
	return max(y + (c - y) * 1.08f, 0.0f);
}

// The season colour of a leaf of species s: its unfolding age, its own colour wave in autumn (by its fall
// order: the first to fall colour first), the share of colour B by the leaf's hash and light, browning before the
// fall. x of the result's w: the leaf's state 0 live .. 1 dead (gloss, translucency).
float4	shrub_leaf_colour_k	(uint s, float4 K0, float rank, float fall, float light, float h, float pheno)
{
	const float4 K2 = shrub_seas(s, 2);
	const float4 P1 = shrub_prof(s, 1), P4 = shrub_prof(s, 4);
	const float3 young = shrub_seas(s, 3).rgb, summer = shrub_seas(s, 4).rgb;
	const float3 aut_a = shrub_seas(s, 5).rgb, aut_b = shrub_seas(s, 6).rgb, dead = shrub_seas(s, 7).rgb;
	// Young leaves are the flush colour for their first weeks out.
	const float age = saturate((K0.x + pheno - rank) * 4.0f);
	float3 c = lerp(young, shrub_live_green(summer), age);
	// The autumn wave: each leaf colours over its own window (K2.z of the bush's progress) starting where its fall
	// order puts it, the first to fall first.
	const float spread = max(K2.z, 0.02f);
	const float a = saturate((K0.z + pheno - fall * (1.0f - spread)) / spread);
	const float b_share = saturate(P4.x + P4.y * (light - 0.5f) + (frac(h * 7.31f) - 0.5f) * 0.6f);
	const float3 autumn = lerp(aut_a, aut_b, step(frac(h * 3.17f), b_share));
	c = lerp(c, autumn, smoothstep(0.0f, 0.6f, a));
	c = lerp(c, dead, smoothstep(1.0f - 0.4f * P4.w, 1.0f, a) * P4.w);
	// Per leaf a value and a hue step (the species' jitter).
	c *= 1.0f + P1.z * (frac(h * 13.7f) * 2.0f - 1.0f);
	c = lerp(c, c.gbr * float3(1.0f, 1.0f, 0.9f), P1.w * frac(h * 29.3f) * 0.5f);
	return float4(max(c, 0.0f), a);
}

// The colour of a crown's middle leaf now, without any one leaf's draw: the young flush or the summer green, then
// colours A and B mixed at the species' share along the autumn wave (the light the crown scatters onto its wood and
// fruit; one leaf's hash picked colour B for every species and its value and hue jitter on top).
float3	shrub_leaf_colour_mean	(uint s)
{
	const float4 K0 = shrub_seas(s, 0), K2 = shrub_seas(s, 2);
	const float4 P4 = shrub_prof(s, 4);
	const float3 c0 = lerp(shrub_seas(s, 3).rgb, shrub_live_green(shrub_seas(s, 4).rgb), saturate((K0.x - 0.5f) * 4.0f));
	const float spread = max(K2.z, 0.02f);
	const float a = saturate((K0.z - 0.5f * (1.0f - spread)) / spread);
	const float3 autumn = lerp(shrub_seas(s, 5).rgb, shrub_seas(s, 6).rgb, saturate(P4.x));
	const float3 c = lerp(c0, autumn, smoothstep(0.0f, 0.6f, a));
	return max(lerp(c, shrub_seas(s, 7).rgb, smoothstep(1.0f - 0.4f * P4.w, 1.0f, a) * P4.w), 0.0f);
}

#endif // DA_SHRUB_COMMON_H
