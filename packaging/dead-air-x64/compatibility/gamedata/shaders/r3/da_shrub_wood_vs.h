#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The wood's vertex shading that the SpeedTree models' wood shares (da_tree_mesh_wood_vs.h): the output to
// da_shrub_wood.ps and the bark's outputs of a vertex - the species' tile a whole number of times round each ring and
// its real size along the axis, the bark darkening inside the crown, the young growth in the twig colour, the snow on
// the upper side, a tree's upper bark in its zone; the meshes have no junction (shrub_join_none). SHRUB_SHADOW: the
// shadow maps', depth only. SHRUB_WOOD_FAR: the far wood (da_shrub_wood_far.ps) - the bark's mean worked out per
// vertex.

#include "common.h"
#include "da_velocity.h"
#include "da_shrub_common.h"
#ifndef SHRUB_SHADOW
#include "da_shrub_snow.h"
#endif

#ifdef SHRUB_WOOD_FAR
// The far wood's (da_shrub_wood_far.ps): the bark's mean colour with its zone, lichen, algae, snow and the crown's light
// worked out here - a far tree's wood took seventeen interpolants a vertex for a bark under a pixel.
struct v2p_shrub_wood
{
	float4	hpos		: SV_Position;
	float4	hpos_cur	: TEXCOORD0;
	float4	hpos_prev	: TEXCOORD1;
	float4	pv_g		: TEXCOORD2;	// view-space position, gloss
	float4	n_a			: TEXCOORD3;	// view-space normal, hemi x occlusion
	float4	alb_w		: TEXCOORD4;	// albedo (G-buffer encoding: the lower bark's of a zoned tree), w the far wood's
									// fade (da_tree_mesh_wood_vs.h)
	float4	up_z		: TEXCOORD5;	// a zoned tree's upper bark's albedo, the zone's share at the vertex (-1 none)
	float4	pr_k		: TEXCOORD6;	// the bark's rest position (the near wood's pr), the boundary run's frequency
};
#else
struct v2p_shrub_wood
{
	float4	hpos		: SV_Position;
#ifndef SHRUB_SHADOW
	float4	hpos_cur	: TEXCOORD0;	// z the snow's albedo (red, G-buffer encoding, the far shade on it)
	float4	hpos_prev	: TEXCOORD1;	// z the snow's albedo (green)
	float4	pv_g		: TEXCOORD2;	// view-space position, the young twig's gloss
	float4	n_u			: TEXCOORD3;	// view-space normal, the turn round the stem (0..1 from the axis's phase)
	float4	t_v			: TEXCOORD4;	// view-space axis direction, the bark's v (tiles along)
	float4	alb_h		: TEXCOORD5;	// the young twig colour (linear), hemi x occlusion
	float4	lit			: TEXCOORD6;	// the crown's light on the albedo (shrub_crown_light yzw), w the species' bark tile
									// (world metres)
	float4	misc		: TEXCOORD7;	// x bark layer, y young twig (0..1), z snow on the branch's top, w unused (zero)
	float4	moss		: TEXCOORD8;	// x the lichen's share here, y tiles round the axis's base, z handedness (-1
									// mirrored), w algae
	nointerpolation float4	bark	: TEXCOORD9;	// the species' bark tint (linear rgb), its contrast
	nointerpolation float4	bark2	: TEXCOORD10;	// the young growth's share of the bark's detail, the tile's mean luminance,
												// the tiles round the segment's first and last ring
	float	ring		: TEXCOORD11;	// 0 at the segment's first ring .. 1 at its last
	float4	zone		: TEXCOORD12;	// a tree's upper bark: x its layer (-1 none), y its share here, z its tile's
									// mean luminance (negative: it takes the lower's ridges first); w the
									// snow's albedo (blue)
	nointerpolation float	upper_tiles	: TEXCOORD13;	// the upper bark's tiles per the lower's
	float3	pr			: TEXCOORD14;	// the rest position (m from the root, the instance's own offset): the bark's noises
	float3	jn			: TEXCOORD15;	// a second bark mapping near a junction, the parent's - the place against the
										// junction (along the child's way out, across it, along the parent; template metres:
										// linear, the turn and the weight the pixel shader's)
	float	jw			: TEXCOORD16;	// a junction's: the parent segment's fraction there
	nointerpolation float4	jc0	: TEXCOORD17;	// a junction's: the turn's offset, the tiles' offset and scale along the
												// parent, the parent segment's first ring's count of tiles round it
	nointerpolation float4	jc1	: TEXCOORD18;	// a junction's: the parent's profile radius toward the child, the blend's
												// length, the junction's reach (0: no junction), the last ring's count
#endif
};
#endif

// A tree's junction with its parent at a vertex: the weight of the parent's light, level and zone there (1 on the
// parent's surface .. 0 out of a wide blend: the child's first segment crosses the parent's surface far along it, its
// vertices' weights interpolated) and the parent's sky, level byte and radius there (world: an age zone's).
struct shrub_join
{
	float	w;
	float	light;
	uint	level_byte;
	float	r;
};

shrub_join	shrub_join_none	()
{
	shrub_join J;
	J.w = 0.0f;
	J.light = 0.0f;
	J.level_byte = 0u;
	J.r = 0.0f;
	return J;
}

// The whole count of tiles round a ring (r: its radius, model metres; tile: its axis's, world metres).
float	shrub_ring_count	(float r, float scale, float tile)
{
	return max(round(6.2831853f * r * scale / tile), 1.0f);
}

// An axis's tile (m): the species' tile on every axis a tile round and more - one scale over a tree's trunk and its
// limbs (each axis's own, a whole number round its base girth, met a limb's bark with its trunk's at a fifth to half
// again the size) -, a thinner one's base girth (axis_r: its base radius, template metres; its single tile shrinks both
// ways rather than squeezing its lenticels into dashes); the rings' whole counts round them by shrub_ring_count, the
// base ring's in wraps0.
float	shrub_axis_tile	(shrub_inst I, float axis_r, out float wraps0)
{
	const float girth0 = 6.2831853f * max(axis_r * I.scale, 1e-4f);
	const float species_tile = SHRUB_BARK_TILE * max(shrub_prof(I.species, 8).w, 0.25f);
	const float tile = min(species_tile, girth0);
	wraps0 = max(round(girth0 / tile), 1.0f);
	return tile;
}

#if !defined(SHRUB_SHADOW) && !defined(SHRUB_WOOD_FAR)
// The bark's outputs of a wood vertex (da_shrub_wood.ps): q its bent position, n and t its normal and the axis's
// direction there (world), C the ring's centre (world, unbent), u the turn round the stem (0..1 from the axis's
// phase), s the arclength along the axis (template metres), r_a and r_b the segment's first and last ring's radii and
// r_true this vertex's (template metres; the last two world), level the wood's
// level (the element's level byte: 0x80 a dead stub, 0x40 a prickle), light its sky visibility, ring 0 or 1, axis
// radius, length and base height (template space) and phase, the young growth's share (twig), the rest position
// (world, unbent: the bark's noises) and the junction there (its weight and the parent's sky and level: J).
void	shrub_wood_outputs	(inout v2p_shrub_wood O, shrub_inst I, float3 q, float3 n, float3 t, float3 C, float u, float s,
	float r_a, float r_b, float r_true, uint level_byte, float light, uint ring, float axis_r, float axis_len,
	float axis_base_y, float axis_phase, float twig_in, float3 q_rest, shrub_join J)
{
	const float3 root = float3(I.xf[0].w, I.xf[1].w, I.xf[2].w);
	const float view_z = max(dot(C - da_shrub_cam.xyz, da_shrub_fwd.xyz), 0.05f);
	// (The noises' space: metres from the root, each instance its own offset.)
	// (Up to 64 m: a world projection's coordinates over the tile stay a few hundred, its texel exact in fp32.)
	O.pr = q_rest - root + float3(shrub_u01(shrub_hash(I.seed * 3u + 1u)), shrub_u01(shrub_hash(I.seed * 3u + 2u)), shrub_u01(shrub_hash(I.seed * 3u + 3u))) * 64.0f;
	O.jn = 0.0f;
	O.jw = 1.0f;
	O.jc0 = 0.0f;
	O.jc1 = 0.0f;
	// The bark: the axis's tile (shrub_axis_tile: the species' on every axis a tile round and more; a thin twig's
	// single tile shrinks both ways rather than squeezing its lenticels into dashes), its real size along the axis and
	// a whole number of them round each ring - the count held from the base squeezed a tapering
	// stem's bark into slivers, a hawthorn's plates into smooth elephant skin. The pixel shader takes the turn round
	// the stem (0..1) times the count of the segment's first and of its last ring and blends the two along it where
	// they differ (one count interpolated between them seamed and twisted the bark; a count blended about each half
	// double-exposed every stem whose girth asked about a half); each axis's pattern turned and shifted its own way (no
	// two stems alike). A child near its junction takes the very counts of its parent's rings.
	float wraps0;
	const float tile = shrub_axis_tile(I, axis_r, wraps0);
	const float wraps_a = shrub_ring_count(r_a, I.scale, tile);
	const float wraps_b = shrub_ring_count(r_b, I.scale, tile);
	O.n_u = float4(mul((float3x3)m_WV, n), u);
	O.t_v = float4(mul((float3x3)m_WV, t), s * I.scale / tile + axis_phase * 7.0f);
	O.ring = ring != 0u ? 1.0f : 0.0f;

	// Bark on the stems and branches, the twig colour on the young growth (the tip of a branch, every twig and
	// shoot).
	const uint level = level_byte & 0x3Fu;
	// A dead stub of the stool (the level byte's top bit, da_shrubs.cpp pack_template): old wood, its bark without the
	// young growth's colour; a prickle or thorn (the next bit) in the species' own colour (a rose's red-brown hooks; in
	// the twig green they hid on the green canes).
	const bool stub = (level_byte & 0x80u) != 0u;
	const bool prickle = (level_byte & 0x40u) != 0u;
	const float3 prickle_c = shrub_prof(I.species, 8).rgb;
	// (Toward a junction the parent's: its old wood, its level, its sky.)
	const float twig = (stub ? 0.0f : twig_in) * (1.0f - J.w);
	const uint level_p = J.level_byte & 0x3Fu;
	const float level_f = lerp(float(level), float(level_p), J.w);
	light = lerp(light, J.light, J.w);
	// Snow on the upper side of the stems and branches, less on the thin shoots that shed it: how much, here; where,
	// per pixel (da_shrub_wood.ps: a crisp band along the top - by the vertices of a stem's few sides it washed the
	// whole upper half pale beige).
	const float snow = da_shrub_sun.w * saturate(1.0f - 0.2f * level_f);
	// Occlusion: the sky the vertex sees past the leaves (the model's ambient occlusion), and the base and the
	// stems a little darker than the outer twigs (the crown's own wood and the ground round its foot).
	const float h_rel = saturate((C.y - root.y) / max(axis_len * I.scale + axis_base_y * I.scale, 0.3f));
	const float4 cl = shrub_crown_light(light, I.species, I.dead, shrub_leaf_colour_mean(I.species));
	// (The ground's bounce and the gaps keep a crown's wood out of black: at least a fifth of the sky.)
	const float ao = max(cl.x * lerp(0.7f, 1.0f, saturate(0.25f + 0.2f * level_f + 0.35f * h_rel)), 0.2f);
	O.pv_g = float4(mul(m_WV, float4(q, 1.0f)).xyz, shrub_prof(I.species, 3).z);
	// The young growth's colour, flushed on its upper, sunlit side where the species reddens there (a dog rose's canes).
	const float4 blush = shrub_prof(I.species, 9);
	const float3 young_c = lerp(shrub_seas(I.species, 10).rgb, blush.rgb, blush.w * smoothstep(-0.2f, 0.8f, normalize(n).y));
	O.alb_h = float4(prickle && dot(prickle_c, prickle_c) > 0.0f ? prickle_c : young_c, saturate(I.hemi) * ao);
	// (A tree's old wood takes a third of the crown's tint: a big spruce's trunk inside its crown took its needles' green
	// into its bark, an olive-brown felt - the light round a trunk is the stand's gaps' and the ground's as much as the
	// crown's. w: the species' tile, world metres - the upper bark's tongues.)
	const float3 tint = I.tree ? lerp(cl.yzw, 1.0f, 0.67f * (1.0f - twig)) : cl.yzw;
	const float far_k = shrub_far_shade(light, view_z);
	O.lit = float4(tint * far_k, SHRUB_BARK_TILE * max(shrub_prof(I.species, 8).w, 0.25f));
	float3 snow_c = 0.0f;
	[branch] if (da_shrub_sun.w > 0.0f)
		snow_c = shrub_snow_albedo(da_shrub_up.w > 0.5f) * shrub_to_albedo(far_k.xxx).x;
	O.hpos_cur.z = snow_c.r;
	O.hpos_prev.z = snow_c.g;
	O.misc = float4(shrub_prof(I.species, 5).z, twig, snow, 0.0f);
	// Lichen in sparse blotches on the old wood three centimetres thick and more, most near the foot; a green film of
	// algae on the foot's side away from the sun (its lowest forty centimetres).
	const float old_k = (1.0f - twig) * smoothstep(0.012f, 0.02f, r_true) * lerp(level <= 1u ? 1.0f : 0.0f, level_p <= 1u ? 1.0f : 0.0f, J.w);
	const float foot = saturate(1.0f - (C.y - root.y - I.ground) / 0.4f);
	const float3 sun_xz = normalize(float3(da_shrub_sun.x, 0.0f, da_shrub_sun.z) + float3(1e-4f, 0.0f, 0.0f));
	const float shade_side = saturate(-dot(normalize(float3(n.x, 0.0f, n.z) + float3(1e-4f, 0.0f, 0.0f)), sun_xz) + 0.25f);
	O.moss = float4(shrub_prof(I.species, 5).w * old_k * saturate(1.0f - 1.2f * h_rel), wraps0,
		determinant((float3x3)I.xf) < 0.0f ? -1.0f : 1.0f, shrub_prof(I.species, 5).w * old_k * foot * shade_side);
	// The bark as the species wears it (da_shrub_wood.ps) - a thin dead stub's at half its value, easing back by 4 cm
	// across by its true radius (not the pixel floor's: the same at every distance; a thin dead twig keeps its weathered
	// bark: its tile shrunk to its girth reads its mean, without its fissures' shade a pale dowel; a dead limb keeps
	// its) -, and
	// its tile's mean luminance (the last mip's texel; the texture quality setting may load fewer mips).
	uint tw, th, tn, mips;
	s_shrub_bark_d.GetDimensions(0u, tw, th, tn, mips);
	const float3 bark_mean = pow(max(s_shrub_bark_d.Load(int4(0, 0, int(O.misc.x + 0.5f), int(mips) - 1)).rgb, 0.0f), 2.2f);
	O.bark = shrub_prof(I.species, 7);
	O.bark.rgb *= stub ? lerp(0.55f, 1.0f, smoothstep(0.012f, 0.02f, (ring != 0u ? r_b : r_a) * I.scale)) : 1.0f;
	O.upper_tiles = max(shrub_prof(I.species, 8).w, 0.25f) / max(shrub_prof(I.species, 6).z, 0.25f);
	O.bark2 = float4(shrub_prof(I.species, 6).y, max(dot(bark_mean, float3(0.2126f, 0.7152f, 0.0722f)), 1e-4f), wraps_a, wraps_b);
	// A tree's upper bark (pine's flaky orange above its plated base, a birch's white above its black fissured foot): its
	// zone by the height above the ground at its trunk, by its share of the tree's height there (a young tree's rough
	// foot as low as its height asks) or by the wood's age (its radius), the trunk and the limbs only - the young wood
	// wears the upper bark all along, but a dead twig or stub its weathered old bark (in the young one's smooth skin a
	// dead stub on an old trunk read as a pale dowel).
	O.zone = float4(-1.0f, 0.0f, 1.0f, snow_c.b);
	[branch] if (I.tree)
	{
		const float4 Z = shrub_prof(I.species, 11);
		[branch] if (Z.x >= 0.0f)
		{
			// (The mode, and 4 more where the upper bark takes the lower's ridges first.)
			const float mode = Z.w > 3.5f ? Z.w - 4.0f : Z.w;
			const bool age = mode > 0.5f && mode < 1.5f;
			const float hg = C.y - root.y - I.ground;
			const float x = age ? r_true : (mode > 1.5f ? hg / max(I.tree_h - I.ground, 1.0f) : hg);
			const float zd = Z.z - Z.y + (Z.z >= Z.y ? 1e-4f : -1e-4f);
			const float k_age = smoothstep(0.0f, 1.0f, saturate((x - Z.y) / zd));
			// (An age zone's parent by its own radius.)
			const float k_age_p = age ? smoothstep(0.0f, 1.0f, saturate((J.r - Z.y) / zd)) : k_age;
			const float k = lerp(level >= 2u && !stub ? 1.0f : k_age, level_p >= 2u ? 1.0f : k_age_p, J.w);
			const float3 upper_mean = pow(max(s_shrub_bark_d.Load(int4(0, 0, int(Z.x + 0.5f), int(mips) - 1)).rgb, 0.0f), 2.2f);
			// (z: the upper bark's mean luminance, negative where it takes the ridges first.)
			O.zone.xyz = float3(Z.x, k, max(dot(upper_mean, float3(0.2126f, 0.7152f, 0.0722f)), 1e-4f) * (Z.w > 3.5f ? -1.0f : 1.0f));
		}
	}
}
#endif

#if !defined(SHRUB_SHADOW) && defined(SHRUB_WOOD_FAR)
// The far wood's colour of a bark (its mean in the species' tint, its cavity's): the young growth's over it, the lichen's
// and the algae's means.
float3	shrub_far_colour	(shrub_inst I, float3 bark, float cavity, float twig, float old_k, float h_rel, float foot, float shade_side,
	float3 young_c)
{
	const float3 LUMW = float3(0.2126f, 0.7152f, 0.0722f);
	float3 c = lerp(bark, young_c, twig) * lerp(1.0f, cavity, 0.35f);
	// (The lichen's blotches as their mean - a tenth of an old stem, half covering it - and the algae on the foot's
	// shaded side.)
	const float lichen = shrub_prof(I.species, 5).w * old_k * saturate(1.0f - 1.2f * h_rel);
	c = lerp(c, dot(c, LUMW) * 1.15f * float3(0.93f, 1.03f, 0.9f), 0.075f * saturate(lichen * 3.0f));
	return lerp(c, c * float3(0.8f, 1.0f, 0.7f), saturate(shrub_prof(I.species, 5).w * old_k * foot * shade_side) * 0.6f);
}

// The far wood's outputs (da_shrub_wood_far.ps), the near ones' arguments: the bark as its tile's mean (its last mip) in
// the species' tint - a zoned tree's lower and upper barks' both, the zone's share at the vertex and the rest position
// for the pixel shader's hem (the near bark's boundary run; its lenses are under a pixel there) -, the young growth's
// colour, the cavity's, the lichen's and the algae's means, the snow, the crown's light.
void	shrub_wood_outputs	(inout v2p_shrub_wood O, shrub_inst I, float3 q, float3 n, float3 t, float3 C, float u, float s,
	float r_a, float r_b, float r_true, uint level_byte, float light, uint ring, float axis_r, float axis_len,
	float axis_base_y, float axis_phase, float twig_in, float3 q_rest, shrub_join J)
{
	const float3 root = float3(I.xf[0].w, I.xf[1].w, I.xf[2].w);
	const float view_z = max(dot(C - da_shrub_cam.xyz, da_shrub_fwd.xyz), 0.05f);
	const uint level = level_byte & 0x3Fu;
	const bool stub = (level_byte & 0x80u) != 0u;
	const float twig = stub ? 0.0f : twig_in;
	const float snow = da_shrub_sun.w * saturate(n.y * 1.6f - 0.3f) * saturate(1.0f - 0.2f * float(level));
	const float h_rel = saturate((C.y - root.y) / max(axis_len * I.scale + axis_base_y * I.scale, 0.3f));
	const float4 cl = shrub_crown_light(light, I.species, I.dead, shrub_leaf_colour_mean(I.species));
	const float ao = max(cl.x * lerp(0.7f, 1.0f, saturate(0.25f + 0.2f * float(level) + 0.35f * h_rel)), 0.2f);
	uint tw, th, tn, mips;
	s_shrub_bark_d.GetDimensions(0u, tw, th, tn, mips);
	const float4 lower = s_shrub_bark_d.Load(int4(0, 0, int(shrub_prof(I.species, 5).z + 0.5f), int(mips) - 1));
	float3 bark = pow(max(lower.rgb, 0.0f), 2.2f), bark_up = bark;
	float cavity = lower.a, cavity_up = lower.a, zone_k = -1.0f;
	[branch] if (I.tree)
	{
		const float4 Z = shrub_prof(I.species, 11);
		[branch] if (Z.x >= 0.0f)
		{
			const float mode = Z.w > 3.5f ? Z.w - 4.0f : Z.w;
			const bool age = mode > 0.5f && mode < 1.5f;
			const float hg = C.y - root.y - I.ground;
			const float x = age ? r_true : (mode > 1.5f ? hg / max(I.tree_h - I.ground, 1.0f) : hg);
			const float zd = Z.z - Z.y + (Z.z >= Z.y ? 1e-4f : -1e-4f);
			zone_k = level >= 2u && !stub ? 1.0f : smoothstep(0.0f, 1.0f, saturate((x - Z.y) / zd));
			const float4 upper = s_shrub_bark_d.Load(int4(0, 0, int(Z.x + 0.5f), int(mips) - 1));
			bark_up = pow(max(upper.rgb, 0.0f), 2.2f);
			cavity_up = upper.a;
		}
	}
	// (A thin dead stub's bark at half its value, easing back by 4 cm across.)
	const float3 tint = shrub_prof(I.species, 7).rgb * (stub ? lerp(0.55f, 1.0f, smoothstep(0.012f, 0.02f, (ring != 0u ? r_b : r_a) * I.scale)) : 1.0f);
	const float4 blush = shrub_prof(I.species, 9);
	const float3 young_c = lerp(shrub_seas(I.species, 10).rgb, blush.rgb, blush.w * smoothstep(-0.2f, 0.8f, normalize(n).y));
	const float old_k = (1.0f - twig) * smoothstep(0.012f, 0.02f, r_true) * (level <= 1u ? 1.0f : 0.0f);
	const float foot = saturate(1.0f - (C.y - root.y - I.ground) / 0.4f);
	const float3 sun_xz = normalize(float3(da_shrub_sun.x, 0.0f, da_shrub_sun.z) + float3(1e-4f, 0.0f, 0.0f));
	const float shade_side = saturate(-dot(normalize(float3(n.x, 0.0f, n.z) + float3(1e-4f, 0.0f, 0.0f)), sun_xz) + 0.25f);
	const float far_k = shrub_far_shade(light, view_z);
	const float3 lit = (I.tree ? lerp(cl.yzw, 1.0f, 0.67f * (1.0f - twig)) : cl.yzw) * far_k;
	float3 snow_c = 0.0f;
	[branch] if (snow > 0.0f)
		snow_c = shrub_snow_albedo(da_shrub_up.w > 0.5f) * shrub_to_albedo(far_k.xxx).x;
	// (The cavity's shade on the normal's occlusion by the zone's share here: the hem's tongues are the pixel shader's.)
	const float cavity_k = lerp(cavity, cavity_up, saturate(zone_k));
	O.pv_g = float4(mul(m_WV, float4(q, 1.0f)).xyz,
		lerp(lerp(0.015f, 0.008f + 0.05f * shrub_prof(I.species, 3).z, twig), SHRUB_SNOW_GLOSS, snow));
	O.n_a = float4(mul((float3x3)m_WV, n), saturate(I.hemi) * ao * lerp(1.0f, cavity_k, 0.7f));
	O.alb_w = float4(lerp(shrub_to_albedo(shrub_far_colour(I, bark * tint, cavity, twig, old_k, h_rel, foot, shade_side, young_c) * lit),
		snow_c, snow), 0.0f);
	O.up_z = float4(0.0f, 0.0f, 0.0f, zone_k);
	O.pr_k = 0.0f;
	[branch] if (zone_k >= 0.0f)
	{
		O.up_z.rgb = lerp(shrub_to_albedo(shrub_far_colour(I, bark_up * tint, cavity_up, twig, old_k, h_rel, foot, shade_side, young_c) * lit),
			snow_c, snow);
		// (The near wood's rest position and run frequency: the hem's tongues where the near bark has them.)
		O.pr_k = float4(q_rest - root + float3(shrub_u01(shrub_hash(I.seed * 3u + 1u)), shrub_u01(shrub_hash(I.seed * 3u + 2u)),
			shrub_u01(shrub_hash(I.seed * 3u + 3u))) * 64.0f, clamp(0.3f / max(SHRUB_BARK_TILE * max(shrub_prof(I.species, 8).w, 0.25f), 0.05f), 0.6f, 2.5f));
	}
}
#endif
