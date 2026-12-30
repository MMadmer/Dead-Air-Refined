#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The leaves' vertex shading that the SpeedTree models' foliage shares (da_tree_mesh_leaf_vs.h): a leaf's output to
// da_shrub_leaf.ps and da_shrub_leaf_shadow.ps, its fate in the season (unfolded once the plant's leaf-out passes its
// rank and grown over the next weeks, gone once the fall passes its fall order, both shrinking over a sliver of the
// order, never popping) and its size, and its look in the G-buffer (the season's colour, the snow, the crown's light
// and normal, the translucency and the gloss). SHRUB_SHADOW: the shadow maps' output, the texture's coverage cut in
// the shadow pixel shader; no look.

#include "common.h"
#include "da_velocity.h"
#include "da_shrub_common.h"
#ifndef SHRUB_SHADOW
#include "da_shrub_snow.h"
#endif

struct v2p_shrub_leaf
{
	float4	hpos		: SV_Position;
#ifdef SHRUB_SHADOW
	float4	tex			: TEXCOORD0;	// u, v, layer, flags (shrub_leaf_flags)
#else
	float3	hpos_cur	: TEXCOORD0;	// the clip position's x, y, w (da_velocity's)
	float3	hpos_prev	: TEXCOORD1;
	float3	pv			: TEXCOORD2;	// view-space position
	float2	uv			: TEXCOORD3;	// the leaf texture's
	// The leaf's constants, flat: a leaf of a few pixels is a pair of triangles, and its eleven interpolated vectors' set-up
	// was most of its cost. x the face normal (view space, the upper side), y the side (view space, toward the texture's
	// +u), z the crown's normal (view space), all octahedral; w the upper albedo (G-buffer encoding) and hemi x occlusion
	// (shrub_leaf_u8x4).
	nointerpolation uint4	a	: TEXCOORD4;
	// x the underside albedo and the translucency, y a sprig's twig albedo and the layer, z the leaf's width on the screen
	// (px) and the gloss (f16 each), w the flags (kind + 8 if mirrored + 16 x bite), the snow's share of the upper albedo
	// (bits 8 .. 15) and the fold along the midrib (rad, f16).
	nointerpolation uint4	b	: TEXCOORD5;
#endif
};

// A leaf's fate in the season (a SpeedTree model's leaf, da_tree_mesh_leaf_vs.h): its orders a
// (leaf-out) and b (fall) shifted by the plant's own days early or late and by own, held inside the season keys' ends (the
// share out 1 is every leaf out, the share down 1 every leaf down - a late tree's last leaves past 1 hung on all winter,
// pale flecks on bare poplars); how far it is out and still on. A tree's marcescent leaves - its last to fall,
// shrub_marcescent's share of them (on an old tree the inner, lower crown's, where its autumn order leaves them) - hang on
// withered from their fall through the winter and drop as its buds break; a Red Forest pine's dead needles stay on all
// year.
struct shrub_leaf_fate
{
	float	rank, fall;
	float	out_k, stay_k;
	bool	withered;
};

shrub_leaf_fate	shrub_leaf_fate_of	(shrub_inst I, uint sp, float4 K0, float a, float b, float own)
{
	shrub_leaf_fate F;
	const float early = shrub_early(I, sp);
	F.rank = clamp(a - early + own, 0.025f, 0.975f);
	F.fall = clamp(b - early * 0.5f + own, 0.025f, 0.975f);
	F.out_k = saturate((K0.x - F.rank) * 40.0f);
	F.stay_k = saturate((F.fall - K0.w) * 40.0f);
	F.withered = false;
	[branch] if (I.tree)
	{
		if (I.red)
			F.out_k = F.stay_k = 1.0f;
		else if (b > 1.0f - shrub_marcescent(I, sp) && (F.stay_k < 1.0f || K0.x < 0.02f))
		{
			F.withered = true;
			F.out_k = F.stay_k = 1.0f;
		}
	}
	return F;
}

// The leaf's size: the cohort's growth, its own expansion over its first weeks out, the survivors' growth. (Once the
// whole bush is out the last cohort has grown too: the lead closes as the leaf-out completes.)
float	shrub_leaf_grow	(shrub_leaf_fate F, float4 K0)
{
	const float expand = F.withered ? 1.0f : smoothstep(0.0f, 0.25f, K0.x - F.rank + 0.25f * saturate((K0.x - 0.75f) * 4.0f));
	return (F.withered ? 1.0f : K0.y) * lerp(0.35f, 1.0f, expand) * F.out_k * F.stay_k;
}

#ifndef SHRUB_SHADOW
// A leaf's look in the G-buffer into O.a and O.b: its season's colour, the snow, the crown's light,
// the translucency and the gloss. n and t: its normal and its texture's side (world), mirror: -1 mirrored, crown: the crown's
// normal there (world, not normalized), light: its exposure, px_w: its width on the screen,
// flags: shrub_leaf_flags', at: its place at rest in the model, n_rest: its normal before the wind (world).
void	shrub_leaf_look	(inout v2p_shrub_leaf O, shrub_inst I, uint sp, float4 K0, float rank, float fall, bool withered, float light,
	float hash, uint kind, float3 n, float3 t, float mirror, float3 crown, float3 to_eye, float view_z, float px_w, float layer,
	float fold, uint flags, float3 at, float3 n_rest)
{
	const float4 P0 = shrub_prof(sp, 0);
	// Colour: the season's, per leaf; the underside lighter and, for the willows' silvery ones, bluer.
	float4 col = shrub_leaf_colour_k(sp, K0, rank, fall, light, hash, 0.0f);
	if (I.red || withered)
		col = float4(shrub_seas(sp, 7).rgb * (1.0f + shrub_prof(sp, 1).z * (frac(hash * 13.7f) * 2.0f - 1.0f)), 1.0f);
	const float4 P1 = shrub_prof(sp, 1);
	const float3 upper = col.rgb;
	float3 under = lerp(upper * P1.x, shrub_seas(sp, 8).rgb, 0.5f * (1.0f - col.w));
	under.b *= 1.0f + P1.y;
	// The light inside the crown: the outer top open, the inside and the underside in its shade, lit green; past the
	// near cascade, the self-shadow its shadow maps lose.
	const float4 cl = shrub_crown_light(light, sp, false, col.rgb);
	const float far_k = shrub_far_shade(light, view_z);
	float3 upper_e = shrub_to_albedo(upper * cl.yzw * far_k);
	// Snow settles on the upward faces of the leaves still on in winter (evergreens, early snow): a leaf's by its own
	// facing; a needle sprig's - turned to the eye, its own facing level - by the crown's there (the snow caps a
	// conifer's branches on the crown's upper side; by the sprig's own the near pines stood bare against white clusters
	// behind them), clump by clump, and before the wind: a fluttering leaf would blink in and out of its snow. It
	// is mixed in the G-buffer's encoding, which the light multiplies: a half-snowed leaf is half as bright as snow.
	float snow = 0.0f, snow_share = 0.0f;
	[branch] if (da_shrub_sun.w > 0.0f)
	{
		const float3 n_snow = kind == SHRUB_LEAF_NEEDLES ? normalize(n_rest + 2.0f * normalize(crown)) : n_rest;
		snow = shrub_snow_cap(da_shrub_sun.w * saturate(n_snow.y * 1.8f - 0.4f), shrub_snow_draw(at));
		[branch] if (snow > 0.0f)
		{
			const float shade = shrub_to_albedo(far_k.xxx).x;
			upper_e = lerp(upper_e, shrub_snow_albedo(da_shrub_up.w > 0.5f) * shade, snow);
			snow_share = snow * shade;
		}
	}
	const uint alb_h = shrub_leaf_u8x4(upper_e, saturate(I.hemi) * cl.x);
	// (A withered leaf is dry and thick: little light through it - backlit at the living leaves' share it glowed red. No
	// more comes through a snowed one.)
	const uint und_t = shrub_leaf_u8x4(shrub_to_albedo(under * cl.yzw * far_k),
		lerp(shrub_translucency(P0.x * (withered ? 0.15f : lerp(1.0f, 0.6f, col.w)), to_eye), DA_FOLIAGE_TR_MIN, snow));
	// The G-buffer's gloss scales the sun's specular five times over (combine_1.ps): the species' cuticle gloss
	// (0 matte .. 0.4 a cherry's) maps to a few hundredths, as the blades' (da_grass_blades.cpp row 14).
	// A needle brush's shine scatters over its needles' every angle: a third of a blade's.
	const float gloss = lerp((0.01f + 0.075f * P0.y) * lerp(1.0f, 0.3f, col.w) * lerp(1.0f, 0.5f, smoothstep(10.0f, 40.0f, view_z))
		* (kind == SHRUB_LEAF_NEEDLES ? 0.35f : 1.0f), SHRUB_SNOW_GLOSS, snow);
	// The texture's +u in view space (a mirrored leaf's runs the other way). The crown's normal: part of the light's turn
	// across the bush is the crown's (the production foliage's bent normals; its share by the depth, the pixel shader's).
	O.a = uint4(shrub_oct_pack(normalize(mul((float3x3)m_WV, n))), shrub_oct_pack(normalize(mul((float3x3)m_WV, t) * mirror)),
		shrub_oct_pack(normalize(mul((float3x3)m_WV, crown))), alb_h);
	// A sprig's twig: the young twig colour in the crown's light.
	O.b = uint4(und_t, (shrub_leaf_u8x4(shrub_to_albedo(shrub_seas(sp, 10).rgb * cl.yzw * far_k), 0.0f) & 0xFFFFFFu) | (uint(layer + 0.5f) << 24),
		f32tof16(px_w) | (f32tof16(gloss) << 16), flags | (uint(round(snow_share * 255.0f)) << 8) | (f32tof16(fold) << 16));
}
#endif
