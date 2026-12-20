// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Blade grass, generation (docs/dead-air/GRASS.md; the GoT "compute 1"): one lane per point of a quincunx
// lattice whose density halves per doubling of the distance, 64 lanes per group, the tiles of the frame
// built on the CPU (da_grass_blades.cpp). A lane takes the community of its slot's objects (weighted by the
// stock palette), the species of that community at its point (clonal patches and scattered individuals),
// the ground of the stock slot-box rule, evaluates the season of its blade, survives by the
// coverage-preserving pixel rule, bends with the wind field, the wind motors and the push of every
// creature, and writes 64-byte records into the window of its distance/LOD bin: near to far, so the
// draws get early-Z. A grass leaf lane carries the folded basal pairs of its tuft and the litter of its
// stand (near the camera only), a stem its cauline leaves. Shadow casters of the near and middle sun
// cascades get records of their own.
// FXC SM5: no early return before the group barriers ('alive' instead), Store4 only.

#include "common.h"
#include "da_wind_field.h"
#include "da_detail_common.h"
#include "da_season_common.h"
#include "da_grass_common.h"
#include "da_water_field.h"
#include "da_raw_buffer.h"
#define DA_HZB_SLOT t6
#include "da_hzb.h"

DA_RAW(da_grass_slots, t0);	// level.details slots, 16 bytes each
DA_RAW(da_grass_groups, t2);	// 32 bytes per group: tile, level, flags, lanes; the shadow-only level and flags, the tile's heights
Texture2D<float>	da_grass_ground		: register(t3);	// ground of the slot-box rule, toroidal window
Texture2D<float2>	da_grass_push		: register(t4);	// push of the creatures, toroidal window
Texture2D<float2>	da_grass_push_prev	: register(t5);	// the same, previous frame
DA_RAW_RW(da_grass_blades, u0);
RWByteAddressBuffer	da_grass_counts		: register(u1);
DA_RAW_RW(da_grass_heads, u2);

uniform float4	da_grass_cam;		// xyz camera, w draw radius R
uniform float4	da_grass_fwd;		// xyz camera forward, w minimum width per metre of view depth (k_px x pixel)
uniform float4	da_grass_lod;		// x d1, y d2, z end fade start, w 1 / (R - fade start)
// x where the cover starts to thin (d2), y 1 / the thinning's scale (0 = none), z 1 / the distance over which the stand's
// lanes thin out past d1 (Vulkan).
uniform float4	da_grass_taper;
uniform float4	da_grass_lat;		// x lattice spacing (m), y lattice density (1/m2), z density scale, w height setting
uniform float4	da_grass_time;		// x time, y previous time, z 1 = previous state wanted, w frame & 63
uniform float4	da_grass_sh;		// x near cascade reach, y middle reach, z near texel (m), w middle texel (m)
uniform float4	da_grass_slot;		// x offs_x, y offs_z, z size_x, w size_z
uniform float4	da_grass_gwin;		// ground window: xy first texel, z size (texels), w texel (m)
uniform float4	da_grass_pwin;		// push window: x 1/extent, y half extent, zw centre
uniform float4	da_grass_pwin_prev;
uniform float4	da_grass_snow;		// x 1 = snow lies (sample its depth), y QA: the species every lane grows + 1, z QA: r__dbg_grass,
								// w 1 = the depth hides groups' whole tiles (r__grass_occlusion 4)

uint	grass_dbg	()	{ return uint(da_grass_snow.z + 0.5f); }
#ifdef GRIZZLY_VULKAN
// The kernel this file is compiled as: 1 the select kernel (da_grass_select.cs), 2 the evaluate kernel (da_grass_eval.cs).
#ifndef GRASS_PART
#define GRASS_PART  1
#endif
uniform float4  da_grass_split;     // x the lane list's capacity (lanes), z the records this frame draws (1 the view,
                                    // 2 the near cascade, 4 the middle one)
// x where the far records begin to stand for several blades (m), y 1 / the metres over which their copies grow in, z the
// copies of a record past that (0: none), w their spread (grass_copies, grass_copy_reach): the view's records, and the
// middle cascade's casters.
uniform float4  da_grass_copy;
uniform float4  da_grass_copy_sh;
#if GRASS_PART == 1
RWByteAddressBuffer da_grass_list   : register(u3);
#elif GRASS_PART == 2
ByteAddressBuffer   da_grass_list   : register(t7);
#endif
#endif
uniform float4	da_grass_planes[6];	// view frustum (world): outside when dot(n, p) + d > r
uniform float4	da_grass_bin_d[3];	// upper distance of the 9 view bins
#ifdef GRIZZLY_VULKAN
uniform float4	da_grass_bin_base[5];	// first record of each bin
uniform float4	da_grass_bin_cap[5];	// records each bin holds
#else
uniform float4	da_grass_bin_base[4];	// first record of each bin
uniform float4	da_grass_bin_cap[4];	// records each bin holds
#endif
// x how far a culm rises per metre of water over its root (dead_air_x64_reeds.ltx emerge), y the most it rises (the
// deepest reed bed's: the blades' bounds count with it), z how far a tile's blades reach past it (m: the lanes' jitter
// and clump pull, a laid culm's length)
uniform float4	da_grass_water;
uniform float4	da_grass_wave[4];		// wave, dir2D of the two wind groups (deffer_detail_w_flat.vs)
uniform float4	da_grass_wave_prev[4];

groupshared uint	gs_n[GRASS_NBINS];
groupshared uint	gs_b[GRASS_NBINS];
groupshared uint	gs_hidden;

float	grass_c	(float4 v, uint i)	{ return i == 0u ? v.x : (i == 1u ? v.y : (i == 2u ? v.z : v.w)); }
uint	grass_bin_base	(uint b)	{ return uint(grass_c(da_grass_bin_base[b >> 2], b & 3u)); }
uint	grass_bin_cap	(uint b)	{ return uint(grass_c(da_grass_bin_cap[b >> 2], b & 3u)); }
float	grass_bin_far	(uint b)	{ return grass_c(da_grass_bin_d[b >> 2], b & 3u); }

// Quincunx levels: L_2m = {g : g = 0 mod 2^m}, L_2m+1 = L_2m with (x>>m)+(y>>m) even; density 2^-l, nested.
uint	grass_exact_level	(int2 g)
{
	const uint m = min(firstbitlow(asuint(g.x) | (1u << 30)), firstbitlow(asuint(g.y) | (1u << 30)));
	const int2 h = g >> int(m);
	return min(2u * m + (((h.x & h.y) & 1) != 0 ? 1u : 0u), uint(GRASS_LMAX));
}

// Survival rank, uniform and nested: coarser points survive longest, P(u < f) = f.
float	grass_rank	(int2 g, float hsh)
{
	const uint l = grass_exact_level(g);
	return l < uint(GRASS_LMAX) ? exp2(-float(l + 1u)) * (1.0f + hsh) : exp2(-float(GRASS_LMAX)) * hsh;
}

bool	grass_visible	(float3 c, float r)
{
	[unroll] for (uint i = 0; i < 6; ++i)
	{
		if (dot(da_grass_planes[i].xyz, c) + da_grass_planes[i].w > r)
			return false;
	}
	return true;
}

// Past d2 the cover thins with distance as 1 / sqrt(1 + x^2), x = (d - d2) / scale: smooth at d2, no step anywhere,
// a long tail. The blades reach half again as far as the detail radius (da_grass_blades.cpp sets the scale), and the
// ground tint takes the opening gaps over.
float	grass_taper	(float d)
{
	const float x = max(d - da_grass_taper.x, 0.0f) * da_grass_taper.y;
	return rsqrt(1.0f + x * x);
}

// The share of the stand's lanes the view draws at d whatever their width on the screen: all of them up to d1, then
// fewer by 1 / (1 + x^2). Past it the pixel rule's share is the larger one.
float	grass_stand	(float d)
{
#ifdef GRIZZLY_VULKAN
	const float x = max(d - da_grass_lod.x, 0.0f) * da_grass_taper.z;
	return 1.0f / (1.0f + x * x);
#else
	return 0.0f;
#endif
}

// The share of keep over which a lane goes: at the middle distance some metres of the player's way.
#ifdef GRIZZLY_VULKAN
#define GRASS_BAND	0.3f
#else
#define GRASS_BAND	0.08f
#endif

// Survival of a lane of rank u under keep, the share of the lanes that live, with the lattice's supply cap (level: the
// tile's enumeration level). cover: the stand's cover the survivors carry, in shares of its lanes at their own width.
// Returns x the width factor (0 = dead), y the share of its height the lane stands at: past keep it shortens over the
// band. (The vertex shader never draws a blade under the pixel floor: one that narrowed stayed whole and went at once.)
float2	grass_keep	(float keep, float cover, float u, uint level)
{
	const float B = GRASS_BAND;
	const float cap = exp2(-float(level)) / (1.0f + B);
	const float k = max(min(keep, cap), 1e-6f);
	const float fade = saturate((k * (1.0f + B) - u) / (B * k));
	const float ek = (k * (1.0f + B) <= 1.0f) ? k * (1.0f + 0.5f * B)
		: k + (k * (1.0f + B) * (1.0f - k) - 0.5f * (1.0f - k * k)) / (B * k);
	return float2(fade > 0.0f ? cover / max(ek, 1e-6f) : 0.0f, fade);
}

// The ground of the stock slot-box rule at xz from 4 point taps of the window: false outside the window,
// where a tap holds no ground, or across a step of more than 0.25 m (kerbs, slab edges).
bool	grass_ground	(float2 xz, out float y, out float3 n)
{
	const float texel = da_grass_gwin.w;
	const float2 f = xz / texel - 0.5f;
	const int2 i0 = int2(floor(f));
	const float2 w = f - float2(i0);
	const int size = int(da_grass_gwin.z);
	const int2 rel = i0 - int2(da_grass_gwin.xy);
	y = 0.0f;
	n = float3(0.0f, 1.0f, 0.0f);
	if (any(rel < 0) || any(rel + 1 >= size))
		return false;
	// The window is 1024, 2048 or 4096 texels: the toroidal wrap is a mask (two's complement covers negatives).
	const int2 t00 = i0 & (size - 1);
	const int2 t11 = (i0 + 1) & (size - 1);
	const float h00 = grass_ground_decode(da_grass_ground.Load(int3(t00.x, t00.y, 0)));
	const float h10 = grass_ground_decode(da_grass_ground.Load(int3(t11.x, t00.y, 0)));
	const float h01 = grass_ground_decode(da_grass_ground.Load(int3(t00.x, t11.y, 0)));
	const float h11 = grass_ground_decode(da_grass_ground.Load(int3(t11.x, t11.y, 0)));
	const float lo = min(min(h00, h10), min(h01, h11));
	const float hi = max(max(h00, h10), max(h01, h11));
	if (lo < -1e20f || hi - lo > 0.25f)
		return false;
	y = lerp(lerp(h00, h10, w.x), lerp(h01, h11, w.x), w.y);
	const float dx = ((h10 - h00) + (h11 - h01)) * 0.5f / texel;
	const float dz = ((h01 - h00) + (h11 - h10)) * 0.5f / texel;
	n = normalize(float3(-dx, 1.0f, -dz));
	return true;
}

float2	grass_push_at	(float2 xz, bool prev)
{
	const float4 win = prev ? da_grass_pwin_prev : da_grass_pwin;
	if (any(abs(xz - win.zw) > win.y))
		return 0.0f;
	const float2 uv = frac(xz * win.x);
	// Wrapping bilinear: the window is toroidal.
	return prev ? da_grass_push_prev.SampleLevel(smp_linear, uv, 0) : da_grass_push.SampleLevel(smp_linear, uv, 0);
}

// ---- Species of a lane -----------------------------------------------------------------------------
// Value noise of the cell lattice at q (0..1).
float	grass_vnoise	(float2 q, uint salt)
{
	const float2 f = floor(q);
	const int2 i = int2(f);
	float2 t = q - f;
	t = t * t * (3.0f - 2.0f * t);
	const float a00 = grass_u01(grass_seed(i, salt)), a10 = grass_u01(grass_seed(i + int2(1, 0), salt));
	const float a01 = grass_u01(grass_seed(i + int2(0, 1), salt)), a11 = grass_u01(grass_seed(i + int2(1, 1), salt));
	return lerp(lerp(a00, a10, t.x), lerp(a01, a11, t.x), t.y);
}

// The species a lane of community c grows. The forbs first: a patch field of the community's forb patch size
// gives each forb its share of the area as clonal patches (goldenrod and nettle clones, lily of the valley
// carpets), where it takes its share of the lanes (and the grass the rest); everywhere each forb also takes a
// small share scattered as single plants. The other lanes are the graminoids: a share scattered as
// individuals (their own hash), the others in clonal patches, both by the graminoids' cover shares.
// The entry of a community's 16 cumulative shares (rows r0..r0+3, unused entries 2) that v falls in: the count of
// the shares at or below it, four vector compares instead of a loop.
uint	grass_cum_index	(uint c, uint r0, float v)
{
	const float4 one = float4(1.0f, 1.0f, 1.0f, 1.0f);
	return uint(dot(step(grass_comm(c, r0), v.xxxx), one) + dot(step(grass_comm(c, r0 + 1u), v.xxxx), one)
		+ dot(step(grass_comm(c, r0 + 2u), v.xxxx), one) + dot(step(grass_comm(c, r0 + 3u), v.xxxx), one));
}

uint	grass_species_pick	(uint c, float2 xz, uint seed)
{
	const uint4 ids = asuint(grass_comm(c, 3));
	const uint nf = min(ids.z, GRASS_COMM_FORBS);
	uint forb = 0xFFu;
	[branch] if (nf > 0u)
	{
		// A forb's clonal patch takes its share of the lanes there (one patch field per community, the cumulative
		// areas say whose patch a point lies in), looked up only for the lanes a patch could take; the scattered
		// forbs take their shares everywhere (their cumulative shares). Most lanes are grass and skip both.
		const float4 C5 = grass_comm(c, 5);
		const uint4 fid = asuint(grass_comm(c, 6));
		const float r_in = grass_u01(grass_hash(seed ^ 0xF0B5u));
		[branch] if (r_in < asfloat(ids.w) && C5.w > 0.0f)
		{
			const float v = grass_patch(xz, C5.x, 0x6F0Bu + c * 0x101u);
			[branch] if (v < C5.w)
			{
				const uint k = min(grass_cum_index(c, 11u, v), nf - 1u);
				if (r_in < grass_comm_f(c, 15u, k))
					forb = (fid[k >> 2] >> ((k & 3u) * 8u)) & 0xFFu;
			}
		}
		const float rf = grass_u01(grass_hash(seed ^ 0xF0B6u));
		[branch] if (forb == 0xFFu && rf < C5.z)
		{
			const uint k = min(grass_cum_index(c, 7u, rf), nf - 1u);
			forb = (fid[k >> 2] >> ((k & 3u) * 8u)) & 0xFFu;
		}
	}
	if (forb != 0xFFu)
		return forb;
	const float4 C0 = grass_comm(c, 0), C1 = grass_comm(c, 1), C2 = grass_comm(c, 2);
	const uint n = clamp(uint(C0.z + 0.5f), 1u, GRASS_COMM_SPECIES);
	const float r = grass_u01(grass_hash(seed ^ 0x5EC1u)) < C0.y ? grass_u01(grass_hash(seed ^ 0x5EC2u))
		: grass_patch(xz, C0.x, 0x7A7Cu + c * 0x1F3Du);
	const float cum[8] = { C1.x, C1.y, C1.z, C1.w, C2.x, C2.y, C2.z, C2.w };
	uint k = n - 1u;
	[unroll] for (int j2 = 7; j2 >= 0; --j2)
	{
		if (uint(j2) < n && r < cum[j2])
			k = uint(j2);
	}
	const uint word = k < 4u ? ids.x : ids.y;
	return (word >> ((k & 3u) * 8u)) & 0xFFu;
}

// A blade's season state (brief 4.3) from the keys of its species.
struct grass_life
{
	bool	thatch;
	float	sen;		// senescence 0 live .. 1 dead
	float	hrel;		// height share of the species' full height
	float	lodge;		// 0 upright .. 1 lodged
	float	stage;		// seed stage
	float	heads;		// share of headed culms
};

grass_life	grass_life_at	(uint p, bool culm, float h_thatch, float h_sen, float h_len, float h_lodge, float hc, bool prev)
{
	const float4 K0 = grass_seas(p, 0, prev), K1 = grass_seas(p, 1, prev), K3 = grass_seas(p, 3, prev);
	grass_life l;
	l.thatch = h_thatch < K0.w;
	const float thr = saturate(0.15f + 0.7f * lerp(h_sen, hc, 0.6f));
	l.sen = l.thatch ? 1.0f : saturate((1.0f - K0.z - thr) / 0.15f + 0.5f);
	l.hrel = l.thatch ? (culm ? lerp(0.4f, 0.9f, h_len) : lerp(0.25f, 0.5f, h_len)) : K0.x;
	const float lodging = l.thatch ? K1.x : K1.y * (1.0f - K0.z);
	const float lthr = lerp(h_lodge, hc, 0.5f);
	l.lodge = smoothstep(lthr - 0.06f, lthr + 0.06f, lodging);
	l.stage = l.thatch ? 1.0f : K1.w;
	l.heads = l.thatch ? K3.w : K1.z;
	return l;
}

// The tip of a blade (rest tilt and facing, length L) displaced by d (world xz, m): new facing and tilt, the
// length kept, never below 5 % of the length above its root. The blade turns its flat side toward where its tip
// leans by as much as it leans: near upright the tip's heading swings round at the least push, and a trampled blade
// rising back past upright as its push faded spun about its length in a frame. Within a twentieth of its length of
// upright it keeps its own facing, at a third it faces its lean (the tip's place is the same either way).
void	grass_lean	(inout float2 facing, inout float tilt, float L, float2 d)
{
	float s, c;
	sincos(tilt, s, c);
	float3 tip = float3(facing.x * s, c, facing.y * s) * L + float3(d.x, 0.0f, d.y);
	tip.y = max(tip.y, 0.05f * L);
	tip = normalize(tip);
	tilt = acos(saturate(tip.y));
	const float hl = length(tip.xz);
	if (hl > 1e-4f)
	{
		const float2 to = tip.xz / hl;
		const float turn = atan2(facing.x * to.y - facing.y * to.x, dot(facing, to)) * smoothstep(0.05f, 0.35f, hl);
		float st, ct;
		sincos(turn, st, ct);
		facing = float2(facing.x * ct - facing.y * st, facing.x * st + facing.y * ct);
	}
}

// The forces on a lane's blades at this or the previous frame: the tip's lean per metre of upright height
// (the stock tuft's wind field, waves and motors, the creatures' push, the slope), the wind strength and the
// push share. Every term grows with the height, so the basal leaves of a lane share their leaf's forces.
struct grass_force
{
	float2	lean;
	float	wind;
	float	push;
};

// The gusts grow with the distance, as Ghost of Tsushima's ("increased over a range to give a more noticeable look at a
// distance"; its live GustScaleRangeHighFreq is 25-75 m): from 25 m to 75 m the gusts and lulls round the mean lean and
// a passing tongue's lean go to 2.5 times theirs - a blade far off sways under a pixel, and a gust ran across the far
// meadow unseen. GoT's GustScaleAmountHighFreq is 5, on a gust map that is faint by the camera; the mod's gusts are
// whole there, and five times a storm's tongue would press the far stand to the bend's cap, flat. The mean lean, the
// motors and the push stay; a deepened lull stops at upright (taken past it, a far blade leaned into the wind).
// r__dbg_grass 1024 (QA): none.
float	grass_gust_k	(float d)	{ return (grass_dbg() & 1024u) != 0u ? 1.0f : 1.0f + 1.5f * smoothstep(25.0f, 75.0f, d); }

grass_force	grass_force_at	(float3 root, float hemi, uint grp, float stiff, float4 W, float2 downhill, float H, bool prev, float gust_k)
{
	const float4 wave = prev ? da_grass_wave_prev[grp * 2u] : da_grass_wave[grp * 2u];
	const float4 dir = prev ? da_grass_wave_prev[grp * 2u + 1u] : da_grass_wave[grp * 2u + 1u];
	const float4 field = prev ? da_wind_field_prev : da_wind_field;
	detail_wind w = detail_wind_at(root, hemi, field, wave, dir);
	const float sway_mean = detail_sway_mean(field);
	w.dp = max(sway_mean + (w.dp - sway_mean) * gust_k, min(w.dp, 0.0f));
	w.flow.y *= gust_k;
	// The wave, the gust lean and the bob follow the real wind (field.z, 0..1.25): the gust field's
	// amplitude never drops below 0.6, so without this a dead calm still rocked every blade. The motors stay
	// whole: a boot or a blast moves grass in any weather.
	const float calm_k = smoothstep(0.03f, 0.45f, field.z);
	w.flow.y *= calm_k;
	const float inten = H * w.dp * (0.05f + 0.95f * w.shelter) * w.flow.x * calm_k;
	// The stock tuft's bend at the tip (motors included, capped short of lying flat), softened by stiffness.
	float2 d = detail_bend_tail(root, w, H, 1.0f, inten, prev) * lerp(1.25f, 0.5f, stiff) * W.x;
	// The creatures' push: lean away along the push, harder for soft blades.
	const float2 push = grass_push_at(root.xz, prev);
	grass_force f;
	f.push = saturate(length(push));
	d += push * (H * 0.9f * lerp(1.0f, 0.7f, stiff) * W.z);
	// Downhill (GoT): blades on a slope lean down it.
	d += downhill * (H * W.w);
	f.lean = d / H;
	f.wind = saturate(w.flow.x * w.dp * (0.05f + 0.95f * w.shelter)) * calm_k * (1.0f - f.push);
	return f;
}

// A blade's shape under its lane's forces: the shape the vertex shader draws (it adds only the bob).
grass_shape	grass_apply	(grass_shape rest, grass_force f, float4 W)
{
	grass_shape s = rest;
	const float2 d = f.lean * max(s.height * cos(s.tilt), 0.02f);
	grass_lean(s.facing, s.tilt, s.height, d);
	s.bend += W.y * saturate(length(d) / max(s.height, 1e-3f)) + 0.4f * f.push;
	s.wind = f.wind;
	return s;
}


// Everything a surviving lane writes.
struct grass_lane
{
	bool		rec_v, rec_n, rec_m, headed, culm, thatch, cut, forb;
	uint		flags, head_type, cauline, basal, litter;
	uint		seed, species, comm;
	float3		root;
	float2		centre;
	float		d, wmin, base_raise;
	// Metres a reed bed's blade rises for the water over its root (the slot's emergence, da_grass_blades.cpp).
	float		emerge;
	// The lowest ground the lane may root on: a meadow object's stock box base where a reed bed took the slot's box
	// down to its bed under the water (-1e9: none).
	float		floor_y;
	grass_shape	cur, prev;
	grass_force	f_cur, f_prev;
	// The width and the height factor of the lane in the view and in the two sun cascades (grass_keep).
	float2		wv, wn, wm;
	float		sen, hc, ao, stage, snow, head_eq, head_area, head_len, head_w, height_k, hrel, end_fade;
	uint		leaves;		// a stem's leaves, of which L.cauline are drawn
	// The stand's lean at the lane (the set and a laid patch): the tip's displacement per unit of blade, and how laid;
	// the way its swathe is combed (grass_comb), for the lane's basal pairs and litter too.
	float2		lean, comb;
	// laid: how far the lane lies in a laid patch; comb_k: how far its lodged leaves turn to the swathe's way.
	float		laid, comb_k;
	float2		nground;
#ifdef GRIZZLY_VULKAN
	// The records the select kernel found the lane may keep: 1 the view, 2 the near cascade, 4 the middle one.
	uint        chan;
#endif
};

// A basal pair as evaluated: its rest shapes now and on the previous frame, root, width scale, colour state.
struct grass_basal_rec
{
	grass_shape	rest, rest_prev;
	float3		root;
	float2		ws;		// the width and the height factor (grass_keep)
	float		sen;
	uint		flags;
};

// The direction a lodged mat lies in at xz: wind, rain and the snow's load lay a stand down in swathes a few
// metres across, each combed one way (the angle turns smoothly with a value noise of 4 m cells), partly down
// the slope. A lodged blade at a random facing of its own made a mat of crossed sticks.
float2	grass_comb	(float2 xz, float2 downhill)
{
	const float a = grass_vnoise(xz * 0.25f, 0xC0B1u) * 12.566371f;
	return normalize(float2(cos(a), sin(a)) + downhill + 1e-5f);
}

// r__dbg_grass 2048 (QA): the stand without its disorder - every blade at its species' mean habit.
bool	grass_neat	()	{ return (grass_dbg() & 2048u) != 0u; }

// The height of the stand patch to patch (0..1, 0.5 its mean): the soil, the water and the years differ over a few
// metres, and a stand of one height everywhere ends in a ruled line against the sky. Shared by every species: a rich
// spot raises them all.
float	grass_patch_height	(float2 xz)
{
	return 0.6f * grass_vnoise(xz * 0.31f, 0x48E1u) + 0.4f * grass_vnoise(xz * 1.05f, 0x48E2u);
}

// The stand's lean at xz, the tip's displacement per unit of blade (grass_lean): its set - a whole stretch leaning one
// way by the last wind and rain, more as the season wears it (set: rad at the most) - and its laid patches, a few
// metres across, pressed halfway down by a storm or an animal's bed (prone: how far the species goes down, 0..1 of 62
// degrees; share: the season's). Both lie with the swathes a lodged mat is combed by (comb: grass_comb there).
float2	grass_stand_lean	(float2 xz, float2 comb, float set, float prone, float share, float wear, out float laid_now)
{
	const float a_set = set * lerp(0.3f, 1.0f, wear) * (0.3f + 0.7f * grass_vnoise(xz * 0.14f, 0x5E77u));
	// (The season's share grows the patches - the odd bed in June, a third of the stand after the autumn's storms -,
	// the species' proneness how far down they lie.)
	const float patch = 0.65f * grass_vnoise(xz * 0.29f, 0x1A1Du) + 0.35f * grass_vnoise(xz * 0.83f, 0x1A1Eu);
	const float from = lerp(0.9f, 0.45f, saturate(share));
	laid_now = saturate(prone) * smoothstep(from, from + 0.16f, patch);
	return comb * tan(min(a_set + laid_now * radians(62.0f), 1.25f));
}

// The share of the basal pairs drawn at d: at the grazing view the taller layer hides them more and more, all of them
// as it starts to thin itself.
float	grass_basal_share	(float d)
{
#ifdef GRIZZLY_VULKAN
	return 1.0f - smoothstep(0.5f * da_grass_lod.x, 1.25f * da_grass_lod.x, d);
#else
	return 1.0f - smoothstep(0.6f * da_grass_lod.x, da_grass_lod.x + 0.35f * (da_grass_lod.y - da_grass_lod.x), d);
#endif
}

// The k-th basal leaf pair of a leaf lane (GoT's dense base of short folded leaves): a short arching
// leaf of the tuft beside the lane's root, of its own cohort, size and facing (away from the clump
// centre). False = not drawn.
bool	grass_basal	(grass_lane L, uint k, uint p, out grass_basal_rec R)
{
	const float4 P20 = grass_prof(p, 20), P21 = grass_prof(p, 21), P22 = grass_prof(p, 22);
	float h[12];
	{
		uint s = grass_hash(L.seed ^ (0xBA5A1u + k * 0x9E3779B9u));
		[unroll] for (uint i = 0; i < 12; ++i)
		{
			s = grass_hash(s + 0x6C8E9CF5u);
			h[i] = grass_u01(s);
		}
	}
	// Beside the lane's root on the local ground plane, pulled into the tuft.
	const float a = h[0] * 6.2831853f;
	float2 xz = L.root.xz + float2(cos(a), sin(a)) * (0.015f + 0.05f * h[1]);
	xz = lerp(xz, L.centre, 0.25f);
	const float ny = sqrt(saturate(1.0f - dot(L.nground, L.nground)));
	R.root = float3(xz.x, L.root.y - dot(L.nground, xz - L.root.xz) / max(ny, 0.3f), xz.y);

	// The youngest leaves of the tuft cure last: the base stays green into autumn.
	const float h_sen = lerp(h[3], 1.0f, 0.4f);
	const grass_life life = grass_life_at(p, false, h[2], h_sen, h[4], h[5], L.hc, false);
	const grass_life life_prev = grass_life_at(p, false, h[2], h_sen, h[4], h[5], L.hc, true);
	R.sen = life.sen;
	R.flags = ((L.seed + (k + 1u) * 0x5BD1u) & 0xFFFFu) | grass_species_bits(p) | GRASS_F_FOLD | GRASS_F_BASAL
		| (life.thatch ? GRASS_F_THATCH : 0u);
	const float hmax = lerp(P20.x, P20.y, h[6]) * L.height_k * L.end_fade;
	const float2 away = xz - L.centre;
	const float al = length(away);
	const float2 face = float2(cos(h[7] * 6.2831853f), sin(h[7] * 6.2831853f));
	R.rest.facing = normalize(lerp(face, al > 1e-4f ? away / al : face, 0.65f) + 1e-5f);
	if (life.lodge > 0.0f)
		R.rest.facing = normalize(lerp(R.rest.facing, L.comb, L.comb_k * life.lodge) + 1e-5f);
	const float tilt = lerp(P21.x, P21.y, h[8]);
	R.rest.tilt = lerp(tilt, radians(80.0f), life.lodge);
	R.rest.bend = lerp(lerp(P21.z, P21.w, h[9]), 0.04f, life.lodge);
	R.rest.droop = lerp(P22.x, P22.y, h[10]) * (1.0f - life.lodge);
	R.rest.wind = 0.0f;
	R.rest.height = hmax * life.hrel;
	R.rest.width = lerp(P20.z, P20.w, h[10]);
	R.rest_prev = R.rest;
	R.rest_prev.tilt = lerp(tilt, radians(80.0f), life_prev.lodge);
	R.rest_prev.height = hmax * life_prev.hrel;
	// The stand's set and its laid patches take the base along, by half.
	grass_lean(R.rest.facing, R.rest.tilt, 1.0f, L.lean * 0.5f);
	grass_lean(R.rest_prev.facing, R.rest_prev.tilt, 1.0f, L.lean * 0.5f);
	R.rest.bend = lerp(R.rest.bend, 0.06f, 0.6f * L.laid);
	R.ws = 0.0f;
	// Buried by snow, pressed under a patch of it like the lane's leaf, or too short to read.
	if (R.rest.height <= 0.01f || L.base_raise + R.rest.height * cos(R.rest.tilt) - L.snow <= 0.03f
		|| L.snow > lerp(0.01f, 0.04f, h[1]))
		return false;
	R.rest.bend += 0.6f * saturate(L.snow / R.rest.height);
	R.rest_prev.bend = R.rest.bend;
	const float keep = grass_basal_share(L.d);
	R.ws = grass_keep(keep, keep, h[11], 0u) * float2(1.0f, L.wv.y);
	return R.ws.x > 0.0f;
}

// The k-th litter pair of a leaf lane: the felt of an old meadow - last years' leaves and straw lying matted
// on the ground under the stand, each pair combed with its swathe, weathered (the vertex shader colours it
// from the species' thatch and straw). Static, never in the shadows, inside d1 only (the lane decided the
// count: no snow on it).
void	grass_litter	(grass_lane L, uint k, out grass_shape S, out float3 root, out uint flags)
{
	const float4 C4 = grass_comm(L.comm, 4);
	float u[8];
	{
		uint s = grass_hash(L.seed ^ (0x1177Du + k * 0x9E3779B9u));
		[unroll] for (uint i = 0; i < 8; ++i)
		{
			s = grass_hash(s + 0x6C8E9CF5u);
			u[i] = grass_u01(s);
		}
	}
	const float a = u[0] * 6.2831853f;
	const float2 xz = L.root.xz + float2(cos(a), sin(a)) * (0.02f + 0.11f * u[1]);
	const float ny = sqrt(saturate(1.0f - dot(L.nground, L.nground)));
	// On the ground, under the tussock's lift.
	root = float3(xz.x, L.root.y - L.base_raise - dot(L.nground, xz - L.root.xz) / max(ny, 0.3f) + 0.004f, xz.y);
	const float fa = u[2] * 6.2831853f;
	S.facing = normalize(lerp(float2(cos(fa), sin(fa)), L.comb, 0.55f) + 1e-5f);
	S.tilt = radians(lerp(79.0f, 87.0f, u[3]));
	S.bend = lerp(0.02f, 0.08f, u[4]);
	S.droop = 0.0f;
	S.wind = 0.0f;
	S.height = lerp(C4.y, C4.z, u[5]) * L.height_k;
	S.width = C4.w * lerp(0.7f, 1.3f, u[6]);
	flags = ((L.seed + (k + 7u) * 0x2F1Bu) & 0xFFFFu) | grass_species_bits(L.species) | GRASS_F_FOLD | GRASS_F_LITTER;
	// Shorter towards d1, where the stand's under-layer of the ground tint takes over, and as its lane goes.
	S.height *= (1.0f - smoothstep(0.6f * da_grass_lod.x, da_grass_lod.x, L.d)) * L.wv.y;
	S.width = max(S.width, L.wmin);
}

#ifdef GRIZZLY_VULKAN
// The early out of a lane of species p (grass_evaluate's): false for a lane that ends there, and for every lane under
// r__dbg_grass 64.
bool    grass_early_pass    (int2 g, float h15, float2 xz, uint p, bool culm, uint level, uint tflags)
{
	const float dist = distance(xz, da_grass_cam.xz);
	const float dens_ub = grass_prof(p, 6).x * da_grass_lat.z * grass_seas(p, 2, false).w * grass_seas(p, 3, false).z
		* max(grass_prof(p, 8).y, 1.0f) / max(da_grass_lat.y, 1e-3f);
	const float wide = grass_prof(p, 27).x;
	const float depth = max(0.45f * (dist - 0.6f), 0.05f);
	// The view and the middle cascade keep 1 / grass_copies of their lanes: the fewest copies a lane can have stand for.
	const float copies = grass_copies(da_grass_copy, dist - 0.6f);
	const float copies_sh = grass_copies(da_grass_copy_sh, dist - 0.6f);
	float ub = (tflags & 1u) != 0u
		? saturate(max(wide / (da_grass_fwd.w * depth) * grass_taper(dist - 0.6f) * (culm ? 1.0f : 3.0f), grass_stand(dist - 0.6f)))
			* dens_ub / copies : 0.0f;
	if ((tflags & 2u) != 0u)
		ub = max(ub, saturate(wide / (2.0f * da_grass_sh.z)) * dens_ub);
	if ((tflags & 4u) != 0u)
		ub = max(ub, saturate(wide / (3.0f * da_grass_sh.w)) * dens_ub / copies_sh);
	if ((grass_dbg() & 8u) == 0u && grass_rank(g, h15) >= min(ub * (1.0f + GRASS_BAND), exp2(-float(level))))
		return false;
	return (grass_dbg() & 64u) == 0u;
}
#endif

// One lane of species p in community c: clump, ground, season, snow, keep, wind (h: the lane's 16 hashes).
void	grass_evaluate	(inout grass_lane L, int2 g, uint seed, float h[16], float2 xz, uint p, uint c, float hemi, uint level,
	uint tflags)
{
	const float4 P6 = grass_prof(p, 6);
	const bool culm = h[2] < P6.y;
	const bool folded = !culm && P6.w > 0.5f;
	L.culm = culm;
	L.seed = seed;
	L.species = p;
	L.comm = c;

#ifdef GRIZZLY_VULKAN
	// (The evaluate kernel grows only the lanes the select kernel took past it.)
#if GRASS_PART != 2
	if (!grass_early_pass(g, h[15], xz, p, culm, level, tflags))
		return;
#endif
#else
	// Early out, before the species' tables are read: the most this lane could keep - its species' widest lane,
	// at the nearest its root can lie in view depth (a point in the frustum lies at least 0.45 of its distance
	// deep; the clump pull moves it 0.6 m at most), every density factor at its top, in the view a leaf's
	// basal cover at its most - is below its rank: the keep would drop it after all the work below. Most lanes of the middle
	// and far field end here.
	{
		const float dist = distance(xz, da_grass_cam.xz);
		const float dens_ub = P6.x * da_grass_lat.z * grass_seas(p, 2, false).w * grass_seas(p, 3, false).z
			* max(grass_prof(p, 8).y, 1.0f) / max(da_grass_lat.y, 1e-3f);
		const float wide = grass_prof(p, 27).x;
		const float depth = max(0.45f * (dist - 0.6f), 0.05f);
		// The view's cover thins with distance, the casters' does not (the keep below).
		float ub = (tflags & 1u) != 0u
			? saturate(max(wide / (da_grass_fwd.w * depth) * grass_taper(dist - 0.6f) * (culm ? 1.0f : 3.0f), grass_stand(dist - 0.6f)))
				* dens_ub : 0.0f;
		if ((tflags & 2u) != 0u)
			ub = max(ub, saturate(wide / (2.0f * da_grass_sh.z)) * dens_ub);
		if ((tflags & 4u) != 0u)
			ub = max(ub, saturate(wide / (3.0f * da_grass_sh.w)) * dens_ub);
		if ((grass_dbg() & 8u) == 0u && grass_rank(g, h[15]) >= min(ub * (1.0f + GRASS_BAND), exp2(-float(level))))
			return;
		if ((grass_dbg() & 64u) != 0u)
			return;
	}
#endif
	const float4 P0 = grass_prof(p, 0), P1 = grass_prof(p, 1), P2 = grass_prof(p, 2), P3 = grass_prof(p, 3);
	const float4 P4 = grass_prof(p, 4), P5 = grass_prof(p, 5), P7 = grass_prof(p, 7);
	const float4 P8 = grass_prof(p, 8), P9 = grass_prof(p, 9), P10 = grass_prof(p, 10), P11 = grass_prof(p, 11);
	const float4 P13 = grass_prof(p, 13), P19 = grass_prof(p, 19), P22 = grass_prof(p, 22);
	const float4 P28 = grass_prof(p, 28), P30 = grass_prof(p, 30), P31 = grass_prof(p, 31);
	// The stand's disorder (GRASS.md): the season's wear, the share of its laid patches, the lane's own draws.
	const bool neat = grass_neat();
	const float wear = grass_seas(p, 4, false).w, laid_share = grass_seas(p, 5, false).w;
	float q[8];
	{
		uint s = grass_hash(seed ^ 0xD150D3A7u);
		[unroll] for (uint i = 0; i < 8; ++i)
		{
			s = grass_hash(s + 0x9E3779B9u);
			q[i] = grass_u01(s);
		}
	}
	const uint form = uint(P19.z + 0.5f);
	// A pinnate or dissected leaf: near the camera it takes the short bin, whose pixel shader cuts its lobes.
	L.cut = !culm && uint(P19.y + 0.5f) >= GRASS_LEAF_PINNATE;
	L.forb = form != GRASS_FORM_GRAMINOID;

	// The clump, the species' own (da_grass_hash.h; the terrain shades the ground under the same ones).
	float2 centre;
	float cdist;
	uint cid;
	grass_clump(xz, P5.x, p, centre, cdist, cid);
	const float hc = grass_u01(grass_hash(cid ^ 0x51u));
	L.hc = hc;
	// Bare gaps between tufts (sand: cover < 1).
	if (!grass_clump_grows(cid, P5.w))
		return;
	// Pull towards the clump centre (culms keep half of it: they stand inside the tuft).
	xz = lerp(xz, centre, P5.y * (culm ? 0.5f : 1.0f));

	float yG = 0.0f;
	float3 nG = float3(0.0f, 1.0f, 0.0f);
	if (!grass_ground(xz, yG, nG) || yG < L.floor_y)
		return;
	// The water over the root (the level's baked water field): no deeper than the species stands in - a reed a metre and
	// a half, a sedge a span, a meadow grass or a nettle a puddle's (a hand either way at the margin) -, and the culms rise
	// by what is over their own root (the reed bed's deepest water raised every culm of a slot, a shore's too). Without
	// the field the slot's own rise of a reed bed holds.
	[branch] if (da_water_map2.w > 0.5f)
	{
		const float4 wf = da_wf_sample(xz);
		const float wd = wf.y > 0.5f ? max(wf.x - yG, 0.0f) : 0.0f;
		if (wd > grass_prof(p, 27).y * lerp(0.75f, 1.25f, grass_u01(grass_hash(seed ^ 0x3A7Eu))))
			return;
		L.emerge = min(wd * da_grass_water.x, da_grass_water.y);
	}
	L.nground = nG.xz;
	// Tussocks lift the roots in a clump's centre (wet meadow, sedge marsh).
	const bool tussock = grass_u01(grass_hash(cid ^ 0x7055u)) < P9.z;
	const float base_raise = tussock ? lerp(P9.x, P9.y, hc) * saturate(1.0f - (cdist * cdist) / max(P9.w * P9.w, 1e-4f)) : 0.0f;
	const float3 root = float3(xz.x, yG + base_raise, xz.y);
	L.root = root;
	L.centre = centre;
	L.base_raise = base_raise;

	const float3 cam = da_grass_cam.xyz;
	const float d = distance(root, cam);
	L.d = d;
	const float hset = da_grass_lat.w;
#ifdef GRIZZLY_VULKAN
	// (The tallest tuft of the tallest patch: the heights' spread below, the runts' share made up for; a leaf that
	// turns over is up to 1.6 times its length, grass_warp_of. The sphere holds a blade laid flat from its root, and the
	// copies a far record is drawn as.)
	const float hv = neat ? 0.0f : P31.x;
	const float runts_k = neat ? 1.0f : 1.0f / (1.0f - 0.375f * P31.y);
	const float hbound = (max(P0.y * 1.6f, P1.y + P10.z) * runts_k * (1.0f + 0.6f * hv) * (1.0f + hv) + 0.5f) * hset + L.emerge;
	const float3 bound_c = root + float3(0.0f, 0.5f * hbound, 0.0f);
	const float bound_r = 0.75f * hbound + 0.3f + GRASS_COPY_CORNER * grass_copy_reach(da_grass_copy, d);
#endif
#if defined(GRIZZLY_VULKAN) && GRASS_PART == 1
	// A lane of a tile that makes view records only ends outside the frustum before its keep is worked out.
	if ((tflags & 6u) == 0u && !grass_visible(bound_c, bound_r))
		return;
	// The keep of the view and of the two cascades, worked out as below (the same expressions) before the lane's shape,
	// with the view taken as seen wherever it may be (its frustum and depth tests follow): the records the lane may keep.
	// A true upper bound: the margin keeps any rounding on the side of the lane.
	{
		const grass_life le = grass_life_at(p, culm, h[3], h[4], h[5], h[6], hc, false);
		const float4 K2e = grass_seas(p, 2, false), K3e = grass_seas(p, 3, false);
		const float hve = neat ? 0.0f : P31.x;
		const float shade_e = saturate((0.6f - hemi) / 0.3f);
		const float height_ke = lerp(0.85f, 1.15f, lerp(0.5f, hc, P19.x)) * lerp(1.0f, P8.z, shade_e) * hset
			* lerp(1.0f - 0.6f * hve, 1.0f + 0.6f * hve, grass_u01(grass_hash(cid ^ 0x4B1Du))) * lerp(1.0f - hve, 1.0f + hve, grass_patch_height(xz));
		const uint head_kind_e = clamp(uint(P10.x + 0.5f), 1u, 15u);
		const bool disc_e = culm && (head_kind_e == 10u || head_kind_e == 13u);
		const float runts_e = (neat || disc_e) ? 0.0f : P31.y * (culm ? 0.5f : 1.0f);
		float h_own_e = (culm ? lerp(P1.x, P1.y, h[7]) : lerp(P0.x, P0.y, h[7])) / (1.0f - runts_e * (culm ? 0.275f : 0.375f));
		if (q[0] < runts_e)
			h_own_e *= culm ? lerp(0.6f, 0.85f, q[1]) : lerp(0.45f, 0.8f, q[1]);
		const float hmax_e = h_own_e + L.emerge / max(height_ke, 0.1f);
		const float end_fade_e = 1.0f - smoothstep(0.0f, 1.0f, saturate((d - da_grass_lod.z) * da_grass_lod.w));
		float height_e = hmax_e * le.hrel * height_ke * end_fade_e;
		if (le.thatch && culm)
			height_e *= lerp(1.0f, 0.7f, le.lodge);
		if (height_e <= 0.0099f)
			return;
		const float width_e = culm ? lerp(P1.z, P1.w, h[11]) : lerp(P0.z, P0.w, h[11]);
		const bool headed_e = culm && h[12] < P7.x * le.heads;
		const float head_a_e = headed_e ? lerp(P11.x, P11.y, h[14]) * 0.6f * (lerp(P10.y, P10.z, h[13]) * hset) : 0.0f;
		const float4 P23e = grass_prof(p, 23);
		const uint leaves_e = (culm && !(le.thatch && form != GRASS_FORM_GRAMINOID)) ? min(uint(P6.z), GRASS_CAULINE_MAX) : 0u;
		const float leaf_a_e = float(leaves_e) * 0.25f * (P23e.x + P23e.y) * (P23e.z + P23e.w) * height_ke * le.hrel
			* (form != GRASS_FORM_GRAMINOID ? lerp(1.0f, 0.55f, le.sen) : 1.0f);
		const float area_e = width_e + (leaf_a_e + head_a_e) / max(height_e, 0.05f);
		const float dens_e = P6.x * da_grass_lat.z * K2e.w * K3e.z * lerp(1.0f, P8.y, shade_e) / max(da_grass_lat.y, 1e-3f);
		const float copies_e = grass_copies(da_grass_copy, d);
		float kv = 0.0f;
		const bool may_v = (tflags & 1u) != 0u && d < da_grass_cam.w;
		const bool may_n = (tflags & 2u) != 0u && d < da_grass_sh.x;
		const bool may_m = (tflags & 4u) != 0u && d < da_grass_sh.y;
		[branch] if (may_v)
		{
			const float wmin_e = da_grass_fwd.w * max(dot(root - cam, da_grass_fwd.xyz), 0.05f)
				* lerp(1.0f, 1.5f, smoothstep(da_grass_lod.y, 2.5f * da_grass_lod.y, d));
			float cover_k_e = 1.0f;
			[branch] if (!culm && P22.z > 0.0f)
			{
				const float4 P20 = grass_prof(p, 20);
				const float fade_b = 1.0f - grass_basal_share(d);
				const float facing = saturate(abs(dot(cam - root, nG)) / max(0.25f * d, 1e-3f));
				const float basal = 2.0f * P22.z * (P20.x + P20.y) * (P20.z + P20.w) / max((P0.x + P0.y) * (P0.z + P0.w), 1e-6f)
					* (folded ? 0.5f : 1.0f);
				cover_k_e = 1.0f + min(basal, 2.0f) * fade_b * facing;
			}
			kv = saturate(max(area_e / wmin_e * (grass_taper(d) * cover_k_e), grass_stand(d))) * dens_e / copies_e;
		}
		const float kn = saturate(area_e / (2.0f * da_grass_sh.z)) * dens_e;
		const float km = saturate(area_e / (3.0f * da_grass_sh.w)) * dens_e / grass_copies(da_grass_copy_sh, d);
		// (grass_keep: a record lives while the lane's rank lies below its keep, capped by the lattice's supply, and the band.)
		const float cap_e = exp2(-float(level)) / (1.0f + GRASS_BAND);
		const float u_e = grass_rank(g, h[15]) / ((1.0f + GRASS_BAND) * 1.001f);
		L.chan = (may_v && u_e < max(min(kv, cap_e), 1e-6f) ? 1u : 0u) | (may_n && u_e < max(min(kn, cap_e), 1e-6f) ? 2u : 0u)
			| (may_m && u_e < max(min(km, cap_e), 1e-6f) ? 4u : 0u);
		if (L.chan == 0u)
			return;
	}
#endif
#ifdef GRIZZLY_VULKAN
	// Behind a wall, a fence, a barrel or a hill of this frame's depth the lane keeps only its shadow casters.
#if GRASS_PART == 1
	if ((L.chan & 1u) != 0u && !(grass_visible(bound_c, bound_r) && !hzb_sphere_hidden(bound_c, bound_r)))
		L.chan &= ~1u;
#else
	// (tflags: the records the select kernel found the lane may keep.)
	const bool view = (tflags & 1u) != 0u;
	const bool sh_near = (tflags & 2u) != 0u;
	const bool sh_mid = (tflags & 4u) != 0u;
#endif
#else
	// (The tallest tuft of the tallest patch: the heights' spread below, the runts' share made up for; a leaf that
	// turns over is up to 1.6 times its length, grass_warp_of. The sphere holds a blade laid flat from its root.)
	const float hv = neat ? 0.0f : P31.x;
	const float runts_k = neat ? 1.0f : 1.0f / (1.0f - 0.375f * P31.y);
	const float hbound = (max(P0.y * 1.6f, P1.y + P10.z) * runts_k * (1.0f + 0.6f * hv) * (1.0f + hv) + 0.5f) * hset + L.emerge;
	const float3 bound_c = root + float3(0.0f, 0.5f * hbound, 0.0f);
	const float bound_r = 0.75f * hbound + 0.3f;
	// Behind a wall, a fence, a barrel or a hill of this frame's depth the lane keeps only its shadow casters.
	const bool view = (tflags & 1u) != 0u && d < da_grass_cam.w && grass_visible(bound_c, bound_r)
		&& !hzb_sphere_hidden(bound_c, bound_r);
	const bool sh_near = (tflags & 2u) != 0u && d < da_grass_sh.x;
	const bool sh_mid = (tflags & 4u) != 0u && d < da_grass_sh.y;
	if (!view && !sh_near && !sh_mid)
		return;
#endif
#if !defined(GRIZZLY_VULKAN) || GRASS_PART != 1

	// The season of the blade (brief 4.3).
	const grass_life life = grass_life_at(p, culm, h[3], h[4], h[5], h[6], hc, false);
	const grass_life life_prev = grass_life_at(p, culm, h[3], h[4], h[5], h[6], hc, true);
	const float4 K0 = grass_seas(p, 0, false), K2 = grass_seas(p, 2, false), K3 = grass_seas(p, 3, false);
	const float shade = saturate((0.6f - hemi) / 0.3f);
	// The stand is no lawn: its height differs patch to patch (soil, water) and tuft to tuft, and among a tuft's
	// leaves stand the short young ones (and the late, short culms).
	const float height_k = lerp(0.85f, 1.15f, lerp(0.5f, hc, P19.x)) * lerp(1.0f, P8.z, shade) * hset
		* lerp(1.0f - 0.6f * hv, 1.0f + 0.6f * hv, grass_u01(grass_hash(cid ^ 0x4B1Du))) * lerp(1.0f - hv, 1.0f + hv, grass_patch_height(xz));
	// (The others are the longer for the runts among them: the stand's mean length is its species'. A corymb's or an
	// umbel's stem is no runt: its level disc would stand in the grass like a saucer.)
	const uint head_kind = clamp(uint(P10.x + 0.5f), 1u, 15u);
	const bool disc = culm && (head_kind == 10u || head_kind == 13u);
	const float runts = (neat || disc) ? 0.0f : P31.y * (culm ? 0.5f : 1.0f);
	float h_own = (culm ? lerp(P1.x, P1.y, h[7]) : lerp(P0.x, P0.y, h[7])) / (1.0f - runts * (culm ? 0.275f : 0.375f));
	if (q[0] < runts)
		h_own *= culm ? lerp(0.6f, 0.85f, q[1]) : lerp(0.45f, 0.8f, q[1]);
	// (The rise for the water is added at the blade's full height: a reed in a metre of water stands its own height
	// over the surface, as its growth follows the water level.)
	const float hmax = h_own + L.emerge / max(height_k, 0.1f);
	const float end_fade = 1.0f - smoothstep(0.0f, 1.0f, saturate((d - da_grass_lod.z) * da_grass_lod.w));
	L.thatch = life.thatch;
	L.sen = life.sen;
	L.stage = life.stage;
	L.height_k = height_k;
	L.hrel = life.hrel;
	L.end_fade = end_fade;

	// The blade's own tilt and bend out of its species' range, and what the neat mean leaves out: a tuft is tight or
	// open, its outer, older leaves splay out of it (and are the first to yellow), and some culms lean out of the stand
	// - pushed, tangled, under their own head - arching as they go, more of them as the stand wears.
	const float2 tilt_range = culm ? P2.zw : P2.xy;
	const float2 bend_range = culm ? P3.zw : P3.xy;
	float tilt0 = lerp(tilt_range.x, tilt_range.y, h[9]), bend0 = lerp(bend_range.x, bend_range.y, h[10]);
	[branch] if (!neat)
	{
		if (culm)
		{
			// (The rest fan out a little: no two stems of a clump stand alike.)
			if (q[2] < P30.x * lerp(0.35f, 1.0f, life.thatch ? 1.0f : wear))
			{
				tilt0 += P30.y * lerp(0.4f, 1.0f, q[3]);
				bend0 += 0.04f + 0.12f * q[4];
			}
			else
				tilt0 += P30.y * 0.45f * q[3];
		}
		else
		{
			tilt0 *= lerp(0.75f, 1.3f, grass_u01(grass_hash(cid ^ 0x5A1Fu)));
			const float outer = saturate(cdist / max(0.5f * P5.x, 0.01f));
			if (q[2] < P28.x * lerp(0.5f, 1.5f, outer) * lerp(0.7f, 1.3f, wear))
			{
				tilt0 = lerp(tilt0, max(P28.y, tilt0), lerp(0.5f, 1.0f, q[3]));
				if (q[6] < 0.25f + 0.5f * wear)
					L.sen = max(L.sen, lerp(0.5f, 1.0f, q[7]));
			}
		}
		tilt0 = min(tilt0, radians(84.0f));
	}

	grass_shape rest;
	{
		// Facing: random, partly the clump's, partly away from its centre (GoT).
		const float a = h[8] * 6.2831853f;
		float2 face = float2(cos(a), sin(a));
		const float ca = grass_u01(grass_hash(cid ^ 0xFACEu)) * 6.2831853f;
		face = normalize(lerp(face, float2(cos(ca), sin(ca)), P8.w) + 1e-5f);
		const float2 away = xz - centre;
		const float al = length(away);
		if (al > 1e-4f)
			face = normalize(lerp(face, away / al, P5.z) + 1e-5f);
		// A lodged blade lies with its swathe (worked out once a lane: here for a lodged one, below for the rest) -
		// a meadow grass's; a tussock that radiates (its leaves face away from its heart by 0.4 and more) lays its
		// dead leaves as rays round it, the sunburst of a tufted hair-grass or a rush in winter.
		L.comb_k = 0.8f * (1.0f - smoothstep(0.4f, 0.9f, P5.z));
		[branch] if (life.lodge > 0.0f)
		{
			L.comb = grass_comb(xz, -nG.xz * 2.0f);
			face = normalize(lerp(face, L.comb, L.comb_k * life.lodge) + 1e-5f);
		}
		rest.facing = face;
		rest.tilt = lerp(tilt0, radians(80.0f), life.lodge);
		// A lodged blade lies flat along the ground, not in an arch over it.
		rest.bend = lerp(bend0, 0.04f, life.lodge);
		rest.droop = culm ? 0.0f : lerp(P4.x, P4.y, h[10]) * (1.0f - life.lodge);
		rest.wind = 0.0f;
		rest.height = hmax * life.hrel * height_k * end_fade;
		if (life.thatch && culm)
			rest.height *= lerp(1.0f, 0.7f, life.lodge);
		rest.width = culm ? lerp(P1.z, P1.w, h[11]) : lerp(P0.z, P0.w, h[11]);
	}
	grass_shape rest_prev = rest;
	rest_prev.tilt = lerp(tilt0, radians(80.0f), life_prev.lodge);
	rest_prev.height = hmax * life_prev.hrel * height_k * end_fade;
	if (life_prev.thatch && culm)
		rest_prev.height *= lerp(1.0f, 0.7f, life_prev.lodge);
	if (rest.height <= 0.01f)
		return;
	// The clump leans as one (GoT: shared direction), its culms the most.
	{
		const float lean = P22.w * grass_u01(grass_hash(cid ^ 0x1EA4u)) * (culm ? 1.0f : 0.5f);
		const float la = grass_u01(grass_hash(cid ^ 0xD1A5u)) * 6.2831853f;
		const float2 dl = float2(cos(la), sin(la)) * sin(lean);
		grass_lean(rest.facing, rest.tilt, 1.0f, dl);
		grass_lean(rest_prev.facing, rest_prev.tilt, 1.0f, dl);
	}

	// Seed head or inflorescence of a culm: the species' type and size, its share by the season.
	const uint head_type = head_kind;
	const bool headed = culm && h[12] < P7.x * life.heads;
	const float head_len = headed ? lerp(P10.y, P10.z, h[13]) * hset : 0.0f;
	const float head_w = headed ? lerp(P11.x, P11.y, h[14]) : 0.0f;
	L.headed = headed;
	L.head_type = head_type;
	L.head_len = head_len;
	L.head_w = head_w;
	// A culm nods under its head as the seed ripens: the top arches over along its facing.
	[branch] if (headed)
	{
		const float heavy = saturate(head_len / max(0.2f * hset, 0.05f)) * lerp(0.6f, 1.4f, h[13]);
		const float nod = smoothstep(0.3f, 0.8f, life.stage) * heavy, nod_prev = smoothstep(0.3f, 0.8f, life_prev.stage) * heavy;
		grass_lean(rest.facing, rest.tilt, 1.0f, rest.facing * (0.12f * nod));
		grass_lean(rest_prev.facing, rest_prev.tilt, 1.0f, rest_prev.facing * (0.12f * nod_prev));
		rest.bend += 0.08f * nod;
		rest_prev.bend += 0.08f * nod_prev;
	}

	// Snow: buried blades are gone, the rest poke through (brief 3.8); wet early snow lays them down.
	float snow = 0.0f;
	[branch] if (da_grass_snow.x > 0.5f)
		snow = da_snow_depth(xz);
	L.snow = snow;
	if (base_raise + (rest.height + head_len) * cos(rest.tilt) - snow <= 0.03f)
		return;
	// Leaves and a lodged mat lie under a snow patch, pressed flat by its load, so only the stiff standing
	// culms pierce it, upright; the leaves thin out over the patch's last few centimetres instead of ending
	// on a contour line, and bow there under the snow's weight.
	if ((!culm || life.lodge > 0.5f) && snow > lerp(0.01f, 0.04f, grass_u01(grass_hash(seed ^ 0x5B0Du))))
		return;
	const float snow_bend = culm ? 0.0f : 0.6f * saturate(snow / rest.height);
	rest.bend += snow_bend;
	rest_prev.bend += snow_bend;

	// Keep: density x pixel rule, coverage preserved. Culms count with their head's area and their leaves'
	// (the far LOD carries both); density thins without width compensation, the pixel rule with it.
	const float dens = P6.x * da_grass_lat.z * K2.w * K3.z * lerp(1.0f, P8.y, shade);
	// (A folded profile's density counts its strips: one lane for two leaves.)
	// (The casters keep the stand's full density: the thinning is the view's, a field's shadow stays as deep.)
	const float dens_keep = dens / max(da_grass_lat.y, 1e-3f);
	const float4 P23 = grass_prof(p, 23);
	// A forb's dead stem of last year stands bare; a reed's keeps its sheaths.
	const uint leaves = (culm && !(life.thatch && form != GRASS_FORM_GRAMINOID)) ? min(uint(P6.z), GRASS_CAULINE_MAX) : 0u;
	const float leaf_a = float(leaves) * 0.25f * (P23.x + P23.y) * (P23.z + P23.w) * height_k * life.hrel
		* (form != GRASS_FORM_GRAMINOID ? lerp(1.0f, 0.55f, life.sen) : 1.0f);
	const float head_a = headed ? head_w * 0.6f * head_len : 0.0f;
	const float area_w = rest.width + (leaf_a + head_a) / max(rest.height, 0.05f);
	const float u = grass_rank(g, h[15]);
	// The pixel floor widens to 1.5 pixels from d2 to 2.5 d2: the far field's blades are fewer and wider (TAA and
	// the upscalers resolve them the same), its coverage stays exact.
	const float wmin = da_grass_fwd.w * max(dot(root - cam, da_grass_fwd.xyz), 0.05f)
		* lerp(1.0f, 1.5f, smoothstep(da_grass_lod.y, 2.5f * da_grass_lod.y, d));
	L.wmin = wmin;
	// Past its basal pairs (grass_basal_share) a leaf carries their share of the stand's
	// cover in the view, so the canopy's coverage runs on across the fade: a gap between the taller blades
	// looks into the stand's lower leaves, not onto the ground. Only as far as the ground faces the camera (a
	// hill at 10-40 m read as thin pale strokes over dark ground and forbs); at a grazing view the taller
	// layer covers the base anyway and nothing is added. The shadows keep the stand's own leaves: the basal
	// pairs cast none.
	float cover_k = 1.0f;
	[branch] if (!culm && P22.z > 0.0f)
	{
		const float4 P20 = grass_prof(p, 20);
		const float fade_b = 1.0f - grass_basal_share(d);
		const float facing = saturate(abs(dot(cam - root, nG)) / max(0.25f * d, 1e-3f));
		// leaf area of the lane's basal pairs (P22.z pairs of two leaves) over its own (one leaf, two folded)
		const float basal = 2.0f * P22.z * (P20.x + P20.y) * (P20.z + P20.w) / max((P0.x + P0.y) * (P0.z + P0.w), 1e-6f)
			* (folded ? 0.5f : 1.0f);
		cover_k = 1.0f + min(basal, 2.0f) * fade_b * facing;
	}
#ifdef GRIZZLY_VULKAN
	// A record of the view from da_grass_copy.x on, and one of the middle cascade from da_grass_copy_sh.x on, is drawn as
	// grass_copies blades: they keep that share of their lanes less, each at its own width (both the keep and the cover
	// divided).
	const float copies = grass_copies(da_grass_copy, d);
	const float copies_sh = grass_copies(da_grass_copy_sh, d);
#endif
	if (view)
	{
		const float cover = grass_taper(d) * cover_k;
#ifdef GRIZZLY_VULKAN
		L.wv = grass_keep(saturate(max(area_w / wmin * cover, grass_stand(d))) * dens_keep / copies, cover * dens_keep / copies,
			u, level);
#else
		L.wv = grass_keep(saturate(max(area_w / wmin * cover, grass_stand(d))) * dens_keep, cover * dens_keep, u, level);
#endif
		// (Where more lanes stand than their pixels need, each keeps its own width.)
		L.wv.x = L.wv.x > 0.0f ? max(L.wv.x, 1.0f) : 0.0f;
	}
	// The casters keep 2 texels of the near cascade and 3 of the middle one: fewer, wider casters, the same
	// shadow coverage (da_grass_blades.cpp builds the shadow-only tiles for the same widths).
	const float tn = 2.0f * da_grass_sh.z, tm = 3.0f * da_grass_sh.w;
	if (sh_near)
		L.wn = grass_keep(saturate(area_w / tn) * dens_keep, dens_keep, u, level);
	if (sh_mid)
#ifdef GRIZZLY_VULKAN
		L.wm = grass_keep(saturate(area_w / tm) * dens_keep / copies_sh, dens_keep / copies_sh, u, level);
#else
		L.wm = grass_keep(saturate(area_w / tm) * dens_keep, dens_keep, u, level);
#endif
	L.rec_v = L.wv.x > 0.0f;
	L.rec_n = L.wn.x > 0.0f;
	L.rec_m = L.wm.x > 0.0f;
	if (!L.rec_v && !L.rec_n && !L.rec_m)
		return;

	// The stand's set and its laid patches (for the lanes that live: the snow's gate above took the blade as it
	// stands): the culms take all of the set, the leaves the better half, a laid patch everything in it, each blade a
	// little more or less. What was laid last year lies on, whatever the new growth's share of the day.
	[branch] if (life.lodge <= 0.0f)
		L.comb = grass_comb(xz, -nG.xz * 2.0f);
	[branch] if (!neat)
	{
		float laid_now;
		L.lean = grass_stand_lean(xz, L.comb, P31.w, P31.z, life.thatch ? max(laid_share, 0.75f) : laid_share,
			life.thatch ? 1.0f : wear, laid_now);
		L.laid = laid_now;
		const float2 dl = L.lean * (lerp(culm ? 1.0f : 0.6f, 1.0f, laid_now) * lerp(0.7f, 1.15f, q[5]));
		grass_lean(rest.facing, rest.tilt, 1.0f, dl);
		grass_lean(rest_prev.facing, rest_prev.tilt, 1.0f, dl);
	}
	// A corymb's or an umbel's disc is drawn level whatever its stem does: its stem leans no further than a disc can
	// stay level on (laid down with its stand, the disc hung in the grass like a saucer).
	if (disc)
	{
		rest.tilt = min(rest.tilt, radians(16.0f));
		rest_prev.tilt = min(rest_prev.tilt, radians(16.0f));
	}

	// Wind, push, slope: the shape of this and the previous frame.
	const float stiff = culm ? P4.w : P4.z;
	const float2 downhill = -nG.xz * saturate(1.0f - nG.y) * 4.0f;
	const uint grp = (seed >> 7) & 1u;
	const float H = max(rest.height * cos(rest.tilt), 0.02f);
	L.f_cur = (grass_force)0;
	[branch] if ((grass_dbg() & 128u) == 0u)
		L.f_cur = grass_force_at(root, hemi, grp, stiff, P13, downhill, H, false, grass_gust_k(d));
	L.cur = grass_apply(rest, L.f_cur, P13);
	L.f_prev = L.f_cur;
	L.prev = L.cur;
	// The previous frame's forces only where they move a blade by a pixel: past halfway to d2 a gust's lean changes
	// by under half a pixel a frame (the bob, the fast motion, still has its previous time in the vertex shader).
	[branch] if (da_grass_time.z > 0.5f && L.rec_v && d < 0.5f * (da_grass_lod.x + da_grass_lod.y) && (grass_dbg() & 128u) == 0u)
	{
		L.f_prev = grass_force_at(root, hemi, grp, stiff, P13, downhill, max(rest_prev.height * cos(rest_prev.tilt), 0.02f), true,
			grass_gust_k(d));
		L.prev = grass_apply(rest_prev, L.f_prev, P13);
	}

	L.ao = saturate(1.0f - 0.25f * saturate(1.0f - cdist / max(P5.x, 0.02f)));
	L.flags = (seed & 0xFFFFu) | grass_species_bits(p) | (culm ? GRASS_F_CULM : 0u) | (folded ? GRASS_F_FOLD : 0u)
		| (headed ? GRASS_F_HEAD : 0u) | (life.thatch ? GRASS_F_THATCH : 0u) | (culm ? head_type << 24 : 0u);
	// The far culm (a triangle from the root) carries the head and the stem's leaves: their share of its area
	// colours its top, their width equivalent widens it.
	L.head_area = headed ? saturate(head_a / max(area_w * rest.height, 1e-5f)) : 0.0f;
	L.head_eq = 2.0f * (head_a + leaf_a) / max(rest.height, 0.05f);
	// Stems carry their leaves as leaf records right after them up to d2 (they fade out over the last fifth
	// before it, where the culm widens into the far triangle); past half again d1 a forb's dozen leaves are four larger ones
	// of the same area (a leafy column still, at a third of the records; a triangle carrying them read as a
	// field of green paddles there). Grass leaves carry their basal pairs and the litter of the stand.
	const uint drawn = (form != GRASS_FORM_GRAMINOID && d >= 1.5f * da_grass_lod.x) ? min(leaves, 4u) : leaves;
	L.cauline = (d < da_grass_lod.y && (grass_dbg() & 16u) == 0u) ? drawn : 0u;
	L.leaves = leaves;
	const bool grass_leaf = !culm && form == GRASS_FORM_GRAMINOID && L.rec_v;
#ifdef GRIZZLY_VULKAN
	// Past the basal pairs' fade (grass_basal_share) the lane carries none.
	L.basal = (grass_leaf && (grass_dbg() & 1u) == 0u && grass_basal_share(d) > 0.0f) ? min(uint(P22.z + h[14]), GRASS_BASAL_MAX) : 0u;
#else
	L.basal = (grass_leaf && (grass_dbg() & 1u) == 0u) ? min(uint(P22.z + h[14]), GRASS_BASAL_MAX) : 0u;
#endif
	// The litter shows where the sward is thin: all of it in spring and autumn, a fifth under the summer canopy.
	// (A laid patch is a mat: its straws lie on the ground between what still stands, and the soil does not show.)
	const float litter = grass_comm(c, 4).x * lerp(1.0f, 0.2f, K0.y) * (1.0f + 2.0f * L.laid);
	L.litter = (grass_leaf && litter > 0.0f && snow <= 0.01f && d < da_grass_lod.x && (grass_dbg() & 2u) == 0u)
		? min(uint(litter + h[13]), GRASS_LITTER_MAX) : 0u;
#endif
}

// The basal pairs of a lane after its leaf (the evaluated, drawn ones).
grass_shape	grass_kept	(grass_shape s, float2 k)
{
	s.width *= k.x;
	s.height *= k.y;
	return s;
}

void	grass_store_basal	(uint at, grass_basal_rec R, grass_lane L, uint p, float hemi)
{
	const float4 P13 = grass_prof(p, 13);
	const grass_shape c = grass_kept(grass_apply(R.rest, L.f_cur, P13), R.ws);
	const grass_shape q = grass_kept(grass_apply(R.rest_prev, L.f_prev, P13), R.ws);
	DA_STORE4(da_grass_blades, at * GRASS_REC, uint4(asuint(R.root.x), asuint(R.root.y), asuint(R.root.z), R.flags));
	DA_STORE4(da_grass_blades, at * GRASS_REC + 16u, grass_pack_shape(c));
	DA_STORE4(da_grass_blades, at * GRASS_REC + 32u, grass_pack_shape(q));
	DA_STORE4(da_grass_blades, at * GRASS_REC + 48u, uint4(grass_pack_u8(float4(R.sen, L.hc, L.ao, hemi)),
		grass_pack_sn2(L.nground), grass_pack_h2(L.stage, L.snow), 0u));
}

// A litter pair after the lane's basal pairs: dead (senescence 1), static (this frame's shape on both).
void	grass_store_litter	(uint at, grass_shape S, float3 root, uint flags, grass_lane L, float hemi)
{
	DA_STORE4(da_grass_blades, at * GRASS_REC, uint4(asuint(root.x), asuint(root.y), asuint(root.z), flags));
	DA_STORE4(da_grass_blades, at * GRASS_REC + 16u, grass_pack_shape(S));
	DA_STORE4(da_grass_blades, at * GRASS_REC + 32u, grass_pack_shape(S));
	DA_STORE4(da_grass_blades, at * GRASS_REC + 48u, uint4(grass_pack_u8(float4(1.0f, L.hc, L.ao, hemi)),
		grass_pack_sn2(L.nground), grass_pack_h2(L.stage, L.snow), 0u));
}

// One record: the shapes with the width and the height of its list (grass_keep), the colour state.
void	grass_store	(uint at, float2 scale, grass_lane L, float hemi, grass_shape prev)
{
	const grass_shape c = grass_kept(L.cur, scale), q = grass_kept(prev, scale);
	DA_STORE4(da_grass_blades, at * GRASS_REC, uint4(asuint(L.root.x), asuint(L.root.y), asuint(L.root.z), L.flags));
	DA_STORE4(da_grass_blades, at * GRASS_REC + 16u, grass_pack_shape(c));
	DA_STORE4(da_grass_blades, at * GRASS_REC + 32u, grass_pack_shape(q));
	DA_STORE4(da_grass_blades, at * GRASS_REC + 48u, uint4(grass_pack_u8(float4(L.sen, L.hc, L.ao, hemi)),
		grass_pack_sn2(L.nground), grass_pack_h2(L.stage, L.snow), grass_pack_h2(L.head_eq * scale.x, L.head_area)));
}

// The slots [at0, at1) a lane reserved below its bin's cap but could not fill (it needs several consecutive
// records and they run past the cap): a zero shape, which the vertex shaders collapse, so the drawn prefix
// never holds a stale record.
void	grass_store_void	(uint at0, uint at1)
{
	for (uint i = at0; i < at1; ++i)
		DA_STORE4(da_grass_blades, i * GRASS_REC + 16u, uint4(0u, 0u, 0u, 0u));
}

// Leaves on a stem, rooted on its curve at its node and moving with it (the previous frame's root offset rides in
// the record): a reed's on alternate sides, a forb's in a spiral or in opposite pairs turning a quarter per node,
// from the first to the last node (shares of the stem), the upper ones smaller; a dying forb's leaves curl.
// Past half again d1 four of a forb's leaves stand for its dozen: towards it the others shrink away and those four grow into
// their area.
#ifdef GRIZZLY_VULKAN
void	grass_store_cauline_range	(uint at0, uint first, uint n, uint count, float2 scale, grass_lane L, uint p, float hemi,
	bool with_prev)
{
	const float4 P23 = grass_prof(p, 23), P24 = grass_prof(p, 24), P25 = grass_prof(p, 25), P19 = grass_prof(p, 19);
	const float knee = grass_prof(p, 7).w;
	float3 C0, C1, C2, C3, Q0, Q1, Q2, Q3, Sc, Sq;
	const float2 sunk = float2(1.0f, scale.y);
	const grass_shape stem = grass_kept(L.cur, sunk);
	grass_ctrl(stem, L.root, 0.0f, knee, C0, C1, C2, C3, Sc);
	// (HLSL picks no structure by a condition.)
	grass_shape sq = stem;
	if (with_prev)
		sq = grass_kept(L.prev, sunk);
	grass_ctrl(sq, L.root, 0.0f, knee, Q0, Q1, Q2, Q3, Sq);
	// (The stem's warp, as its vertex shader draws it: the leaves of a snapped stem hang with its top, and ride it as
	// it straightens into the far triangle over the last fifth before d2 - the view's; the near cascade's does not.)
	const grass_warp W = grass_warp_of(L.flags, p, 0.0f, grass_neat(), false);
	const grass_warp Wp = grass_warp_plain(W);
	const grass_frame Fc = grass_frame_of(W, C0, C1, C2, C3, Sc, stem.height), Fq = grass_frame_of(W, Q0, Q1, Q2, Q3, Sq, sq.height);
	const float m_far = (with_prev && W.fold_t < 1.0f) ? smoothstep(0.8f * da_grass_lod.y, da_grass_lod.y, L.d) : 0.0f;
	// (The plain frames only for a snapped stem on its way out: a plain warp turns nothing, so the stem's own frames
	// stand for them elsewhere.)
	grass_frame Fcp = Fc, Fqp = Fq;
	[branch] if (m_far > 0.0f)
	{
		Fcp = grass_frame_of(Wp, C0, C1, C2, C3, Sc, stem.height);
		Fqp = grass_frame_of(Wp, Q0, Q1, Q2, Q3, Sq, sq.height);
	}
	const uint mode = uint(P25.y + 0.5f);
	const uint nodes = mode == 2u ? (L.leaves + 1u) >> 1 : L.leaves;
	const float phi0 = grass_u01(grass_hash(L.seed ^ 0xCA01u)) * 6.2831853f;
	// Dying forb leaves curl up. The leaves hand over to the far culm over the last fifth before they end: before
	// d2 in the view, a forb's halfway to d1 in the near sun cascade.
	const float to = with_prev ? da_grass_lod.y : (L.forb ? 0.5f * da_grass_lod.x : 1e9f);
	const float curl = L.forb ? lerp(1.0f, 0.55f, L.sen) : 1.0f;
	const float stays = scale.y * (1.0f - smoothstep(0.8f * to, to, L.d));
	const bool few = with_prev && L.forb && L.leaves > 4u;
	const float merged = few ? smoothstep(da_grass_lod.x, 1.5f * da_grass_lod.x, L.d) : 0.0f;
	const float step4 = float(max(L.leaves, 2u) - 1u) / 3.0f;
	const float grow = lerp(1.0f, sqrt(0.25f * float(L.leaves)), merged);
	for (uint i4 = first; i4 < first + n; ++i4)
	{
		const uint k = count < L.leaves ? uint(float(i4) * step4 + 0.5f) : i4;
		const bool one_of_four = uint(floor(float(k) / step4 + 0.5f) * step4 + 0.5f) == k;
		const float part = (!few || one_of_four) ? grow : 1.0f - merged;
		float u[6];
		{
			uint s = grass_hash(L.seed ^ (0xCA0Bu + k * 0x9E3779B9u));
			[unroll] for (uint i = 0; i < 6; ++i)
			{
				s = grass_hash(s + 0x6C8E9CF5u);
				u[i] = grass_u01(s);
			}
		}
		const uint node = mode == 2u ? k >> 1 : k;
		const float rel = nodes > 1u ? float(node) / float(nodes - 1u) : 0.5f;
		const float tn = lerp(P24.z, P24.w, rel);
		const float size = lerp(1.0f, P25.x, rel);
		float a;
		if (mode == 0u)
			a = phi0 + ((k & 1u) ? 3.14159265f : 0.0f) + (u[0] - 0.5f) * 0.6f;
		else if (mode == 1u)
			a = phi0 + float(k) * 2.3999632f + (u[0] - 0.5f) * 0.4f;
		else
			a = phi0 + float(node) * 1.5707963f + ((k & 1u) ? 3.14159265f : 0.0f) + (u[0] - 0.5f) * 0.3f;
		grass_shape lc;
		lc.facing = float2(cos(a), sin(a));
		lc.height = lerp(P23.x, P23.y, u[1]) * size * L.height_k * L.hrel * part * stays;
		lc.width = lerp(P23.z, P23.w, u[2]) * size * curl * scale.x * part;
		lc.tilt = lerp(P24.x, P24.y, u[3]);
		lc.bend = P25.z * lerp(0.7f, 1.3f, u[4]);
		lc.droop = P25.w * lerp(0.6f, 1.4f, u[5]);
		lc.wind = L.cur.wind;
		float3 r, rq, dr, sx;
		grass_frame_at(W, Fc, tn, r, dr, sx);
		grass_frame_at(W, Fq, tn, rq, dr, sx);
		[branch] if (m_far > 0.0f)
		{
			float3 rp, rqp;
			grass_frame_at(Wp, Fcp, tn, rp, dr, sx);
			grass_frame_at(Wp, Fqp, tn, rqp, dr, sx);
			r = lerp(r, rp, m_far);
			rq = lerp(rq, rqp, m_far);
		}
		const float3 dp = rq - r;
		DA_STORE4(da_grass_blades, (at0 + i4) * GRASS_REC, uint4(asuint(r.x), asuint(r.y), asuint(r.z),
			((L.seed + k * 0x3779u) & 0xFFFFu) | grass_species_bits(p) | GRASS_F_CAULINE | (L.thatch ? GRASS_F_THATCH : 0u)));
		DA_STORE4(da_grass_blades, (at0 + i4) * GRASS_REC + 16u, grass_pack_shape(lc));
		DA_STORE4(da_grass_blades, (at0 + i4) * GRASS_REC + 32u, grass_pack_shape(lc));
		DA_STORE4(da_grass_blades, (at0 + i4) * GRASS_REC + 48u, uint4(grass_pack_u8(float4(L.sen, L.hc, L.ao, hemi)),
			grass_pack_sn2(L.nground), grass_pack_h2(L.stage, dp.y), grass_pack_h2(dp.x, dp.z)));
	}
}

void    grass_store_cauline (uint at0, uint count, float2 scale, grass_lane L, uint p, float hemi, bool with_prev)
{
	grass_store_cauline_range(at0, 0u, count, count, scale, L, p, hemi, with_prev);
}

grass_shape grass_shape_of_lane (grass_shape s, uint j)
{
	grass_shape o;
	o.facing = float2(WaveReadLaneAt(s.facing.x, j), WaveReadLaneAt(s.facing.y, j));
	o.height = WaveReadLaneAt(s.height, j);
	o.width = WaveReadLaneAt(s.width, j);
	o.tilt = WaveReadLaneAt(s.tilt, j);
	o.bend = WaveReadLaneAt(s.bend, j);
	o.wind = WaveReadLaneAt(s.wind, j);
	o.droop = WaveReadLaneAt(s.droop, j);
	return o;
}

// The stem leaves of the wave's lanes (own: the lane writes count of them from at0, with the flags of its record): each
// lane of the wave writes one leaf of any lane's at a time, where that takes fewer passes than each lane writing its
// own (a leaf written so works its stem's frames out again, about two leaves' work). Called by every lane of the wave.
void    grass_store_cauline_wave    (bool own, uint at0, uint count, float2 scale, grass_lane L, uint flags, uint p, float hemi,
	bool with_prev)
{
	const uint n = own ? count : 0u;
	const uint total = WaveActiveSum(n);
	[branch] if (total == 0u)
		return;
	const uint lanes = WaveGetLaneCount();
	const uint rounds = (total + lanes - 1u) / lanes;
	[branch] if (rounds * 3u >= WaveActiveMax(n) + 2u)
	{
		[branch] if (n != 0u)
		{
			grass_lane Ls = L;
			Ls.flags = flags;
			grass_store_cauline_range(at0, 0u, n, n, scale, Ls, p, hemi, with_prev);
		}
		return;
	}
	const uint before = WavePrefixSum(n);
	for (uint r = 0u; r < rounds; ++r)
	{
		const uint item = r * lanes + WaveGetLaneIndex();
		// The lane whose leaves hold the item: the last one whose first leaf is not past it.
		uint j = 0u;
		for (uint step = lanes >> 1; step != 0u; step >>= 1)
		{
			const uint at_step = WaveReadLaneAt(before, j + step);
			if (at_step <= item)
				j += step;
		}
		grass_lane O = (grass_lane)0;
		O.cur = grass_shape_of_lane(L.cur, j);
		O.prev = grass_shape_of_lane(L.prev, j);
		O.root = float3(WaveReadLaneAt(L.root.x, j), WaveReadLaneAt(L.root.y, j), WaveReadLaneAt(L.root.z, j));
		O.flags = WaveReadLaneAt(flags, j);
		O.d = WaveReadLaneAt(L.d, j);
		O.seed = WaveReadLaneAt(L.seed, j);
		O.leaves = WaveReadLaneAt(L.leaves, j);
		O.forb = WaveReadLaneAt(L.forb ? 1u : 0u, j) != 0u;
		O.thatch = WaveReadLaneAt(L.thatch ? 1u : 0u, j) != 0u;
		O.height_k = WaveReadLaneAt(L.height_k, j);
		O.hrel = WaveReadLaneAt(L.hrel, j);
		O.sen = WaveReadLaneAt(L.sen, j);
		O.hc = WaveReadLaneAt(L.hc, j);
		O.ao = WaveReadLaneAt(L.ao, j);
		O.nground = float2(WaveReadLaneAt(L.nground.x, j), WaveReadLaneAt(L.nground.y, j));
		O.stage = WaveReadLaneAt(L.stage, j);
		const uint at_o = WaveReadLaneAt(at0, j), n_o = WaveReadLaneAt(n, j), p_o = WaveReadLaneAt(p, j);
		const uint first = item - WaveReadLaneAt(before, j);
		const float2 scale_o = float2(WaveReadLaneAt(scale.x, j), WaveReadLaneAt(scale.y, j));
		const float hemi_o = WaveReadLaneAt(hemi, j);
		[branch] if (item < total)
			grass_store_cauline_range(at_o, first, 1u, n_o, scale_o, O, p_o, hemi_o, with_prev);
	}
}
#else
void	grass_store_cauline	(uint at0, uint count, float2 scale, grass_lane L, uint p, float hemi, bool with_prev)
{
	const float4 P23 = grass_prof(p, 23), P24 = grass_prof(p, 24), P25 = grass_prof(p, 25), P19 = grass_prof(p, 19);
	const float knee = grass_prof(p, 7).w;
	float3 C0, C1, C2, C3, Q0, Q1, Q2, Q3, Sc, Sq;
	const float2 sunk = float2(1.0f, scale.y);
	const grass_shape stem = grass_kept(L.cur, sunk);
	grass_ctrl(stem, L.root, 0.0f, knee, C0, C1, C2, C3, Sc);
	// (HLSL picks no structure by a condition.)
	grass_shape sq = stem;
	if (with_prev)
		sq = grass_kept(L.prev, sunk);
	grass_ctrl(sq, L.root, 0.0f, knee, Q0, Q1, Q2, Q3, Sq);
	// (The stem's warp, as its vertex shader draws it: the leaves of a snapped stem hang with its top, and ride it as
	// it straightens into the far triangle over the last fifth before d2 - the view's; the near cascade's does not.)
	const grass_warp W = grass_warp_of(L.flags, p, 0.0f, grass_neat(), false);
	const grass_warp Wp = grass_warp_plain(W);
	const grass_frame Fc = grass_frame_of(W, C0, C1, C2, C3, Sc, stem.height), Fq = grass_frame_of(W, Q0, Q1, Q2, Q3, Sq, sq.height);
	const float m_far = (with_prev && W.fold_t < 1.0f) ? smoothstep(0.8f * da_grass_lod.y, da_grass_lod.y, L.d) : 0.0f;
	// (The plain frames only for a snapped stem on its way out: a plain warp turns nothing, so the stem's own frames
	// stand for them elsewhere.)
	grass_frame Fcp = Fc, Fqp = Fq;
	[branch] if (m_far > 0.0f)
	{
		Fcp = grass_frame_of(Wp, C0, C1, C2, C3, Sc, stem.height);
		Fqp = grass_frame_of(Wp, Q0, Q1, Q2, Q3, Sq, sq.height);
	}
	const uint mode = uint(P25.y + 0.5f);
	const uint nodes = mode == 2u ? (L.leaves + 1u) >> 1 : L.leaves;
	const float phi0 = grass_u01(grass_hash(L.seed ^ 0xCA01u)) * 6.2831853f;
	// Dying forb leaves curl up. The leaves hand over to the far culm over the last fifth before they end: before
	// d2 in the view, a forb's halfway to d1 in the near sun cascade.
	const float to = with_prev ? da_grass_lod.y : (L.forb ? 0.5f * da_grass_lod.x : 1e9f);
	const float curl = L.forb ? lerp(1.0f, 0.55f, L.sen) : 1.0f;
	const float stays = scale.y * (1.0f - smoothstep(0.8f * to, to, L.d));
	const bool few = with_prev && L.forb && L.leaves > 4u;
	const float merged = few ? smoothstep(da_grass_lod.x, 1.5f * da_grass_lod.x, L.d) : 0.0f;
	const float step4 = float(max(L.leaves, 2u) - 1u) / 3.0f;
	const float grow = lerp(1.0f, sqrt(0.25f * float(L.leaves)), merged);
	for (uint i4 = 0; i4 < count; ++i4)
	{
		const uint k = count < L.leaves ? uint(float(i4) * step4 + 0.5f) : i4;
		const bool one_of_four = uint(floor(float(k) / step4 + 0.5f) * step4 + 0.5f) == k;
		const float part = (!few || one_of_four) ? grow : 1.0f - merged;
		float u[6];
		{
			uint s = grass_hash(L.seed ^ (0xCA0Bu + k * 0x9E3779B9u));
			[unroll] for (uint i = 0; i < 6; ++i)
			{
				s = grass_hash(s + 0x6C8E9CF5u);
				u[i] = grass_u01(s);
			}
		}
		const uint node = mode == 2u ? k >> 1 : k;
		const float rel = nodes > 1u ? float(node) / float(nodes - 1u) : 0.5f;
		const float tn = lerp(P24.z, P24.w, rel);
		const float size = lerp(1.0f, P25.x, rel);
		float a;
		if (mode == 0u)
			a = phi0 + ((k & 1u) ? 3.14159265f : 0.0f) + (u[0] - 0.5f) * 0.6f;
		else if (mode == 1u)
			a = phi0 + float(k) * 2.3999632f + (u[0] - 0.5f) * 0.4f;
		else
			a = phi0 + float(node) * 1.5707963f + ((k & 1u) ? 3.14159265f : 0.0f) + (u[0] - 0.5f) * 0.3f;
		grass_shape lc;
		lc.facing = float2(cos(a), sin(a));
		lc.height = lerp(P23.x, P23.y, u[1]) * size * L.height_k * L.hrel * part * stays;
		lc.width = lerp(P23.z, P23.w, u[2]) * size * curl * scale.x * part;
		lc.tilt = lerp(P24.x, P24.y, u[3]);
		lc.bend = P25.z * lerp(0.7f, 1.3f, u[4]);
		lc.droop = P25.w * lerp(0.6f, 1.4f, u[5]);
		lc.wind = L.cur.wind;
		float3 r, rq, dr, sx;
		grass_frame_at(W, Fc, tn, r, dr, sx);
		grass_frame_at(W, Fq, tn, rq, dr, sx);
		[branch] if (m_far > 0.0f)
		{
			float3 rp, rqp;
			grass_frame_at(Wp, Fcp, tn, rp, dr, sx);
			grass_frame_at(Wp, Fqp, tn, rqp, dr, sx);
			r = lerp(r, rp, m_far);
			rq = lerp(rq, rqp, m_far);
		}
		const float3 dp = rq - r;
		DA_STORE4(da_grass_blades, (at0 + i4) * GRASS_REC, uint4(asuint(r.x), asuint(r.y), asuint(r.z),
			((L.seed + k * 0x3779u) & 0xFFFFu) | grass_species_bits(p) | GRASS_F_CAULINE | (L.thatch ? GRASS_F_THATCH : 0u)));
		DA_STORE4(da_grass_blades, (at0 + i4) * GRASS_REC + 16u, grass_pack_shape(lc));
		DA_STORE4(da_grass_blades, (at0 + i4) * GRASS_REC + 32u, grass_pack_shape(lc));
		DA_STORE4(da_grass_blades, (at0 + i4) * GRASS_REC + 48u, uint4(grass_pack_u8(float4(L.sen, L.hc, L.ao, hemi)),
			grass_pack_sn2(L.nground), grass_pack_h2(L.stage, dp.y), grass_pack_h2(dp.x, dp.z)));
	}
}
#endif

#ifndef GRIZZLY_VULKAN
[numthreads(64, 1, 1)]
void main(uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
	const uint4 G = DA_LOAD4(da_grass_groups, gid.x * 32u);
	const uint4 G2 = DA_LOAD4(da_grass_groups, gid.x * 32u + 16u);
	const int2 tile = int2(asint(G.x), asint(G.y));
	const uint level = G.z & 0xFFu;
	const uint tsize = 32u << ((G.z >> 8) & 0xFu);
	uint tflags = G.z >> 16;
	// A tile this frame's depth hides from the view (its box against the pyramid, the group's first lane for all of them)
	// keeps only the shadow it casts into the view, at the coarser lattice level the shadow's keep needs: the lanes off
	// that level die before a slot is read, and with no shadow the whole group (expand_tiles grows a tile the HOM hides so).
	if (gi < GRASS_NBINS)
		gs_n[gi] = 0u;
	[branch] if (gi == 0u)
	{
		bool hidden = false;
		[branch] if ((tflags & 1u) != 0u)
		{
			const float st = da_grass_lat.x, mg = da_grass_water.z;
			const float3 lo = float3(float(tile.x) * st - mg, asfloat(G2.y), float(tile.y) * st - mg);
			const float3 hi = float3(float(tile.x + int(tsize)) * st + mg, asfloat(G2.z), float(tile.y + int(tsize)) * st + mg);
			hidden = da_grass_snow.w > 0.5f && hzb_box_hidden(lo, hi);
		}
		gs_hidden = hidden ? 1u : 0u;
		uint was;
		if (hidden)
			da_grass_counts.InterlockedAdd(GRASS_NBINS * 8u, 1u, was);
	}
	GroupMemoryBarrierWithGroupSync();

	// ---- The lattice point of this lane --------------------------------------------------------
	const bool tile_hidden = gs_hidden != 0u;
	const uint keep_level = tile_hidden ? max(level, G2.x & 0xFFu) : level;
	if (tile_hidden)
		tflags = (G2.x >> 8) & 7u;
	const uint lane = (G.w & 0xFFFFu) + gi;
	bool alive = lane < (G.w >> 16) && tflags != 0u;

	const uint m = level >> 1;
	const int step = int(1u << m);
	const uint n = max(tsize >> m, 1u);
	int2 g;
	if ((level & 1u) == 0u)
		g = tile + int2(int(lane % n), int(lane / n)) * step;
	else
	{
		const uint halfn = max(n >> 1, 1u);
		const uint row = lane / halfn, q = lane % halfn;
		const int c = ((tile.x >> int(m)) + (tile.y >> int(m)) + int(row)) & 1;
		g = tile + int2(int(2u * q) + c, int(row)) * step;
	}

	const uint seed = grass_seed(g, 0x6A09E667u);
	float h[16];
	{
		uint s = seed;
		[unroll] for (uint k = 0; k < 16; ++k)
		{
			s = grass_hash(s + 0x9E3779B9u);
			h[k] = grass_u01(s);
		}
	}
	const float s0 = da_grass_lat.x;
	const float jit = 0.5f * s0 * exp2(0.5f * float(min(grass_exact_level(g), 6u)));
	const float2 xz = (float2(g) + 0.5f) * s0 + (float2(h[0], h[1]) * 2.0f - 1.0f) * jit;
	alive = alive && distance(xz, da_grass_cam.xz) < da_grass_cam.w && (!tile_hidden || grass_exact_level(g) >= keep_level);

	// ---- The community of the slot's objects at this point ---------------------------------------
	// The stock palette weighs the slot's objects at the point; one that grows blades is picked by its weight.
	// Their summed weight is the presence: near the camera, from the community's full-presence alpha on, the
	// stand grows at its full density (the stock rule thinned the blades by the palette like its cards, so a
	// meadow painted at alpha 0.4 grew 40 % of its grass), below it the stand thins out to its edge. The same at
	// any distance: 1.6.1 returned to the palette's weight from d1 to d2, and a meadow went half bare at 30-40 m
	// and stayed so to the reach (r__dbg_grass 512 brings it back, QA).
	const int2 sxz = int2(floor(xz * 0.5f)) + int2(da_grass_slot.xy);
	alive = alive && all(sxz >= 0) && sxz.x < int(da_grass_slot.z) && sxz.y < int(da_grass_slot.w);
	uint4 S = uint4(0u, 0u, 0u, 0u);
	if (alive)
		S = DA_LOAD4(da_grass_slots, (uint(sxz.y) * uint(da_grass_slot.z) + uint(sxz.x)) * 16u);
	uint comm = 0u;
	uint picked = 0u;
	{
		const uint ids[4] = { (S.x >> 20) & 63u, (S.x >> 26) & 63u, S.y & 63u, (S.y >> 6) & 63u };
		const float2 f = frac(xz * 0.5f);
		float a[4];
		uint cs[4];
		float total = 0.0f;
		[unroll] for (uint k = 0; k < 4; ++k)
		{
			const uint pal = ((k < 2u) ? S.z : S.w) >> ((k & 1u) * 16u);
			const float4 c4 = float4(pal & 15u, (pal >> 4) & 15u, (pal >> 8) & 15u, (pal >> 12) & 15u) / 15.0f;
			cs[k] = ids[k] != 63u ? grass_id_community(ids[k]) : 0u;
			a[k] = cs[k] != 0u ? lerp(lerp(c4.x, c4.y, f.x), lerp(c4.z, c4.w, f.x), f.y) : 0.0f;
			total += a[k];
		}
		[branch] if (total > 0.0f)
		{
			float r = grass_u01(grass_hash(seed ^ 0x51EDu)) * total;
			bool found = false;
			[unroll] for (uint k2 = 0; k2 < 4; ++k2)
			{
				// The last object with a weight takes the rounding remainder.
				if (!found && a[k2] > 0.0f)
				{
					comm = cs[k2];
					picked = k2;
				}
				if (!found && a[k2] > 0.0f && r < a[k2])
					found = true;
				r -= a[k2];
			}
			const float full = max(grass_comm(comm - 1u, 0).w, 0.05f);
			const float far_k = (grass_dbg() & 512u) != 0u ? smoothstep(0.75f * da_grass_lod.x, da_grass_lod.y, distance(xz, da_grass_cam.xz)) : 0.0f;
			const float presence = (grass_dbg() & 32u) != 0u ? saturate(total) : lerp(saturate(total / full), saturate(total), far_k);
			alive = alive && grass_u01(grass_hash(seed ^ 0xD17Au)) < presence * grass_comm(comm - 1u, 5).y;
		}
	}
	alive = alive && comm != 0u;
	const uint c = alive ? comm - 1u : 0u;
	const uint pin = uint(da_grass_snow.y + 0.5f);
	const uint p = !alive ? 0u : (pin != 0u ? pin - 1u : ((grass_dbg() & 4u) != 0u ? (asuint(grass_comm(c, 3)).x & 0xFFu)
		: grass_species_pick(c, xz, seed)));
	const float hemi = float((S.y >> 16) & 15u) / 15.0f;

	// ---- The blade (only for a lane that is still alive) ----------------------------------------
	grass_lane L = (grass_lane)0;
	// A reed bed's object (the green bits' mask): its blades rise out of the water over their roots (red, 0.1 m).
	const bool bed = (((S.y >> 24) >> picked) & 1u) != 0u;
	L.emerge = bed ? float((S.y >> 20) & 15u) * 0.1f : 0.0f;
	// (A meadow object of a slot a bed took down: not below its stock box, the blue bits' drop over the box's base,
	// less a hand for the base's 0.2 m step.)
	L.floor_y = !bed && (S.y >> 28) != 0u ? float(S.x & 0xFFFu) * 0.2f - 200.0f + float(S.y >> 28) * 0.2f - 0.1f : -1e9f;
	[branch] if (alive)
		grass_evaluate(L, g, seed, h, xz, p, c, hemi, keep_level, tflags);

	// ---- Bins -----------------------------------------------------------------------------------
	const uint lod = L.d < da_grass_lod.x ? 0u : (L.d < da_grass_lod.y ? 1u : 2u);
	uint bin_v = GRASS_VIEW_BINS - 1u;
	{
		const uint first = lod == 0u ? GRASS_BIN_LOD0 : (lod == 1u ? GRASS_BIN_LOD1 : GRASS_BIN_LOD2);
		const uint last = lod == 0u ? GRASS_BIN_LOD1 - 1u : (lod == 1u ? GRASS_BIN_LOD2 - 1u : GRASS_VIEW_BINS - 1u);
		bin_v = last;
		for (uint b = last; b > first; --b)
		{
			if (L.d < grass_bin_far(b - 1u))
				bin_v = b - 1u;
		}
		if (lod == 0u && L.cut)
			bin_v = GRASS_BIN_SHORT;
	}
	const uint cauline_v = L.rec_v ? L.cauline : 0u;
	const uint cauline_n = (L.rec_n && (!L.forb || L.d < 0.5f * da_grass_lod.x)) ? L.cauline : 0u;
	// The lane's basal pairs that are drawn, evaluated once; its litter pairs counted (stored below).
	grass_basal_rec BR[GRASS_BASAL_MAX];
	uint basal_v = 0u;
	[loop] for (uint bk = 0; bk < L.basal; ++bk)
	{
		grass_basal_rec r;
		if (grass_basal(L, bk, p, r))
		{
			BR[basal_v] = r;
			++basal_v;
		}
	}
	const uint litter_v = L.litter;
	const uint extra_v = cauline_v + basal_v + litter_v;
	// A near lane's short leaves (basal pairs, litter, a stem's leaves) take the 7-vertex short bin: thirteen
	// vertices drew a 15 cm basal leaf as finely as a 60 cm one.
	const uint bin_x = lod == 0u ? GRASS_BIN_SHORT : bin_v;
	const bool split = bin_x != bin_v && extra_v != 0u;
	const bool head_v = L.headed && L.rec_v && lod < 2u;
	const bool head_n = L.headed && L.rec_n;
	const uint bin_h = lod == 0u ? GRASS_BIN_HEAD0 : (L.d < 0.5f * (da_grass_lod.x + da_grass_lod.y) ? GRASS_BIN_HEAD1 : GRASS_BIN_HEAD1 + 1u);

	uint o_v = 0u, o_x = 0u, o_n = 0u, o_m = 0u, o_h = 0u, o_hn = 0u;
	if (L.rec_v)
		InterlockedAdd(gs_n[bin_v], split ? 1u : 1u + extra_v, o_v);
	if (L.rec_v && split)
		InterlockedAdd(gs_n[bin_x], extra_v, o_x);
	if (L.rec_n)
		InterlockedAdd(gs_n[GRASS_BIN_SH_NEAR], 1u + cauline_n, o_n);
	if (L.rec_m)
		InterlockedAdd(gs_n[GRASS_BIN_SH_MID], 1u, o_m);
	if (head_v)
		InterlockedAdd(gs_n[bin_h], 1u, o_h);
	if (head_n)
		InterlockedAdd(gs_n[GRASS_BIN_HEAD_SH], 1u, o_hn);
	GroupMemoryBarrierWithGroupSync();
	// One global atomic per bin and group.
	if (gi < GRASS_NBINS && gs_n[gi] != 0u)
	{
		uint first_record;
		da_grass_counts.InterlockedAdd(gi * 4u, gs_n[gi], first_record);
		gs_b[gi] = first_record;
	}
	GroupMemoryBarrierWithGroupSync();

	// ---- Records (the bins' windows are capacity guards) ------------------------------------------
	// A culm's head flag says the head pass draws its head: one that finds no room in its bin is carried by the
	// culm's far triangle instead (a forb's stem widens by it), so a field of flowers past the head budget keeps
	// its colour.
	const bool head_v_fits = head_v && o_h + gs_b[bin_h] < grass_bin_cap(bin_h);
	const bool head_n_fits = head_n && o_hn + gs_b[GRASS_BIN_HEAD_SH] < grass_bin_cap(GRASS_BIN_HEAD_SH);
	const uint flags_all = L.flags;
	uint culm_v = 0xFFFFFFFFu, culm_n = 0xFFFFFFFFu;
	L.flags = head_v_fits ? flags_all : flags_all & ~GRASS_F_HEAD;
	if (L.rec_v)
	{
		const uint at = grass_bin_base(bin_v) + gs_b[bin_v] + o_v;
		const uint n_main = split ? 1u : 1u + extra_v;
		// The extras follow the lane's own record, or open a run of their own in the short bin.
		uint ax = at + 1u;
		bool extras = !split;
		if (o_v + gs_b[bin_v] + n_main <= grass_bin_cap(bin_v))
		{
			grass_store(at, L.wv, L, hemi, L.prev);
			culm_v = at;
		}
		else
		{
			extras = false;
			if (o_v + gs_b[bin_v] < grass_bin_cap(bin_v))
				grass_store_void(at, grass_bin_base(bin_v) + grass_bin_cap(bin_v));
		}
		if (split)
		{
			ax = grass_bin_base(bin_x) + gs_b[bin_x] + o_x;
			extras = o_x + gs_b[bin_x] + extra_v <= grass_bin_cap(bin_x);
			if (!extras && o_x + gs_b[bin_x] < grass_bin_cap(bin_x))
				grass_store_void(ax, grass_bin_base(bin_x) + grass_bin_cap(bin_x));
		}
		[branch] if (extras)
		{
			grass_store_cauline(ax, cauline_v, L.wv, L, p, hemi, true);
			[loop] for (uint bj = 0; bj < basal_v; ++bj)
				grass_store_basal(ax + cauline_v + bj, BR[bj], L, p, hemi);
			[loop] for (uint lj = 0; lj < litter_v; ++lj)
			{
				grass_shape ls;
				float3 lr;
				uint lf;
				grass_litter(L, lj, ls, lr, lf);
				grass_store_litter(ax + cauline_v + basal_v + lj, ls, lr, lf, L, hemi);
			}
		}
	}
	L.flags = head_n_fits ? flags_all : flags_all & ~GRASS_F_HEAD;
	if (L.rec_n)
	{
		const uint at = grass_bin_base(GRASS_BIN_SH_NEAR) + gs_b[GRASS_BIN_SH_NEAR] + o_n;
		if (o_n + gs_b[GRASS_BIN_SH_NEAR] + 1u + cauline_n <= grass_bin_cap(GRASS_BIN_SH_NEAR))
		{
			grass_store(at, L.wn, L, hemi, L.cur);
			grass_store_cauline(at + 1u, cauline_n, L.wn, L, p, hemi, false);
			culm_n = at;
		}
		else if (o_n + gs_b[GRASS_BIN_SH_NEAR] < grass_bin_cap(GRASS_BIN_SH_NEAR))
			grass_store_void(at, grass_bin_base(GRASS_BIN_SH_NEAR) + grass_bin_cap(GRASS_BIN_SH_NEAR));
	}
	L.flags = flags_all & ~GRASS_F_HEAD;
	if (L.rec_m)
	{
		if (o_m + gs_b[GRASS_BIN_SH_MID] < grass_bin_cap(GRASS_BIN_SH_MID))
			grass_store(grass_bin_base(GRASS_BIN_SH_MID) + gs_b[GRASS_BIN_SH_MID] + o_m, L.wm, L, hemi, L.cur);
	}

	// Heads: the culm's record, the head's own size, stage and type (the head VS evaluates the culm's top).
	// A head whose culm found no room still fills its slot, with no culm (0xFFFFFFFF: collapsed).
	const uint head_bits = L.head_type | ((L.thatch ? 1u : 0u) << 4) | ((seed >> 16) << 16);
	if (head_v_fits)
		DA_STORE4(da_grass_heads, (grass_bin_base(bin_h) + gs_b[bin_h] + o_h) * GRASS_HEAD_REC, uint4(culm_v, head_bits, grass_pack_h2(L.head_len * L.wv.y, L.head_w * L.wv.x * L.wv.y), grass_pack_h2(L.stage, L.hc)));
	if (head_n_fits)
		DA_STORE4(da_grass_heads, (grass_bin_base(GRASS_BIN_HEAD_SH) + gs_b[GRASS_BIN_HEAD_SH] + o_hn) * GRASS_HEAD_REC, uint4(culm_n, head_bits, grass_pack_h2(L.head_len * L.wn.y, L.head_w * L.wn.x * L.wn.y), grass_pack_h2(L.stage, L.hc)));
}
#endif

#if defined(GRIZZLY_VULKAN) && GRASS_PART != 0
// ---- The generation in two kernels (Vulkan) --------------------------------------------------------
// The select kernel runs every lane of the groups up to the early out and lists the lanes that pass it (32 bits each:
// the group, the lane, the species, which of the slot's objects it grows from, whether the depth hid the tile); the
// evaluate kernel grows the listed lanes, 64 to a group, and reserves its records per wave. The same lanes, the same
// maths: only the order of the records inside a bin differs, as it already did from group to group.

// A group's tile, its lattice level and the lane's lattice point (the single kernel's).
int2    grass_lattice_point (int2 tile, uint level, uint tsize, uint lane)
{
	const uint m = level >> 1;
	const int step = int(1u << m);
	const uint n = max(tsize >> m, 1u);
	if ((level & 1u) == 0u)
		return tile + int2(int(lane % n), int(lane / n)) * step;
	const uint halfn = max(n >> 1, 1u);
	const uint row = lane / halfn, q = lane % halfn;
	const int c = ((tile.x >> int(m)) + (tile.y >> int(m)) + int(row)) & 1;
	return tile + int2(int(2u * q) + c, int(row)) * step;
}

void    grass_lane_hashes   (uint seed, out float h[16])
{
	uint s = seed;
	[unroll] for (uint k = 0; k < 16; ++k)
	{
		s = grass_hash(s + 0x9E3779B9u);
		h[k] = grass_u01(s);
	}
}

float2  grass_lane_xz   (int2 g, float h0, float h1)
{
	const float s0 = da_grass_lat.x;
	const float jit = 0.5f * s0 * exp2(0.5f * float(min(grass_exact_level(g), 6u)));
	return (float2(g) + 0.5f) * s0 + (float2(h0, h1) * 2.0f - 1.0f) * jit;
}

// The slot under xz (false: off the level's slots).
bool    grass_slot_index    (float2 xz, out uint index)
{
	const int2 sxz = int2(floor(xz * 0.5f)) + int2(da_grass_slot.xy);
	index = 0u;
	if (any(sxz < 0) || sxz.x >= int(da_grass_slot.z) || sxz.y >= int(da_grass_slot.w))
		return false;
	index = uint(sxz.y) * uint(da_grass_slot.z) + uint(sxz.x);
	return true;
}

uint    grass_slot_id   (uint4 S, uint k)
{
	return k == 0u ? (S.x >> 20) & 63u : (k == 1u ? (S.x >> 26) & 63u : (k == 2u ? S.y & 63u : (S.y >> 6) & 63u));
}

// The community of the slot's objects at xz (the single kernel's): the stock palette weighs them, one that grows
// blades is picked by its weight (comm: its community + 1, picked: which of the four); false: its presence there
// leaves the lane out.
bool    grass_palette   (uint4 S, float2 xz, uint seed, out uint comm, out uint picked)
{
	comm = 0u;
	picked = 0u;
	const float2 f = frac(xz * 0.5f);
	float a[4];
	uint cs[4];
	float total = 0.0f;
	[unroll] for (uint k = 0; k < 4; ++k)
	{
		const uint id = grass_slot_id(S, k);
		const uint pal = ((k < 2u) ? S.z : S.w) >> ((k & 1u) * 16u);
		const float4 c4 = float4(pal & 15u, (pal >> 4) & 15u, (pal >> 8) & 15u, (pal >> 12) & 15u) / 15.0f;
		cs[k] = id != 63u ? grass_id_community(id) : 0u;
		a[k] = cs[k] != 0u ? lerp(lerp(c4.x, c4.y, f.x), lerp(c4.z, c4.w, f.x), f.y) : 0.0f;
		total += a[k];
	}
	if (total <= 0.0f)
		return true;
	float r = grass_u01(grass_hash(seed ^ 0x51EDu)) * total;
	bool found = false;
	[unroll] for (uint k2 = 0; k2 < 4; ++k2)
	{
		if (!found && a[k2] > 0.0f)
		{
			comm = cs[k2];
			picked = k2;
		}
		if (!found && a[k2] > 0.0f && r < a[k2])
			found = true;
		r -= a[k2];
	}
	const float full = max(grass_comm(comm - 1u, 0).w, 0.05f);
	const float far_k = (grass_dbg() & 512u) != 0u ? smoothstep(0.75f * da_grass_lod.x, da_grass_lod.y, distance(xz, da_grass_cam.xz)) : 0.0f;
	const float presence = (grass_dbg() & 32u) != 0u ? saturate(total) : lerp(saturate(total / full), saturate(total), far_k);
	return grass_u01(grass_hash(seed ^ 0xD17Au)) < presence * grass_comm(comm - 1u, 5).y;
}

// The lane's place in the reed beds and the meadows of its slot (the single kernel's).
void    grass_lane_bed  (inout grass_lane L, uint4 S, uint picked)
{
	const bool bed = (((S.y >> 24) >> picked) & 1u) != 0u;
	L.emerge = bed ? float((S.y >> 20) & 15u) * 0.1f : 0.0f;
	L.floor_y = !bed && (S.y >> 28) != 0u ? float(S.x & 0xFFFu) * 0.2f - 200.0f + float(S.y >> 28) * 0.2f - 0.1f : -1e9f;
}
#endif

#if defined(GRIZZLY_VULKAN) && GRASS_PART == 1
[numthreads(64, 1, 1)]
void main(uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
	const uint4 G = DA_LOAD4(da_grass_groups, gid.x * 32u);
	const uint4 G2 = DA_LOAD4(da_grass_groups, gid.x * 32u + 16u);
	const int2 tile = int2(asint(G.x), asint(G.y));
	const uint level = G.z & 0xFFu;
	const uint tsize = 32u << ((G.z >> 8) & 0xFu);
	uint tflags = G.z >> 16;
	// (The depth's test of the tile's box: the single kernel's.)
	[branch] if (gi == 0u)
	{
		bool hidden = false;
		[branch] if ((tflags & 1u) != 0u)
		{
			const float st = da_grass_lat.x, mg = da_grass_water.z;
			const float3 lo = float3(float(tile.x) * st - mg, asfloat(G2.y), float(tile.y) * st - mg);
			const float3 hi = float3(float(tile.x + int(tsize)) * st + mg, asfloat(G2.z), float(tile.y + int(tsize)) * st + mg);
			hidden = da_grass_snow.w > 0.5f && hzb_box_hidden(lo, hi);
		}
		gs_hidden = hidden ? 1u : 0u;
		uint was;
		if (hidden)
			da_grass_counts.InterlockedAdd(GRASS_NBINS * 8u, 1u, was);
	}
	GroupMemoryBarrierWithGroupSync();
	const bool tile_hidden = gs_hidden != 0u;
	const uint keep_level = tile_hidden ? max(level, G2.x & 0xFFu) : level;
	if (tile_hidden)
		tflags = (G2.x >> 8) & 7u;
	// A cascade whose kept map is sampled this frame takes no record.
	tflags &= uint(da_grass_split.z + 0.5f);
	const uint lane = (G.w & 0xFFFFu) + gi;
	bool alive = lane < (G.w >> 16) && tflags != 0u;
	const int2 g = grass_lattice_point(tile, level, tsize, lane);
	const uint seed = grass_seed(g, 0x6A09E667u);
	float h[16];
	grass_lane_hashes(seed, h);
	const float2 xz = grass_lane_xz(g, h[0], h[1]);
	alive = alive && distance(xz, da_grass_cam.xz) < da_grass_cam.w && (!tile_hidden || grass_exact_level(g) >= keep_level);

	// The community of the slot's objects at this point.
	uint slot = 0u;
	alive = alive && grass_slot_index(xz, slot);
	uint4 S = uint4(0u, 0u, 0u, 0u);
	if (alive)
		S = DA_LOAD4(da_grass_slots, slot * 16u);
	uint comm = 0u, picked = 0u;
	alive = alive && grass_palette(S, xz, seed, comm, picked);
	alive = alive && comm != 0u;
	const uint c = alive ? comm - 1u : 0u;
	const uint pin = uint(da_grass_snow.y + 0.5f);
	const uint p = !alive ? 0u : (pin != 0u ? pin - 1u : ((grass_dbg() & 4u) != 0u ? (asuint(grass_comm(c, 3)).x & 0xFFu)
		: grass_species_pick(c, xz, seed)));

	const float hemi = float((S.y >> 16) & 15u) / 15.0f;

	// The lane as far as the tests that need no growing: the early out, the clump's gap, the ground, the water, the keep's
	// bound of each record and the view's test. The list names the records it may keep.
	grass_lane L = (grass_lane)0;
	grass_lane_bed(L, S, picked);
	[branch] if (alive)
		grass_evaluate(L, g, seed, h, xz, p, c, hemi, keep_level, tflags);
	const bool take = L.chan != 0u;
	const uint before = WavePrefixCountBits(take);
	const uint listed = WaveActiveCountBits(take);
	uint first = 0u;
	[branch] if (listed != 0u)
	{
		if (WaveIsFirstLane())
			da_grass_counts.InterlockedAdd(GRASS_COUNT_LIST * 4u, listed, first);
		first = WaveReadLaneFirst(first);
	}
	if (take && first + before < uint(da_grass_split.x))
		da_grass_list.Store((first + before) * 4u, gid.x | (gi << 16) | (p << 22) | (L.chan << 28) | (tile_hidden ? 1u << 31 : 0u));
}
#endif

#if defined(GRIZZLY_VULKAN) && GRASS_PART == 2
[numthreads(64, 1, 1)]
void main(uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
	// ---- The listed lane ---------------------------------------------------------------------------
	// (No lane returns: the records are reserved and the stem leaves written by whole waves.)
	const uint index = gid.x * 64u + gi;
	const bool alive = index < min(da_grass_counts.Load(GRASS_COUNT_LIST * 4u), uint(da_grass_split.x));
	const uint e = alive ? da_grass_list.Load(index * 4u) : 0u;
	const uint group = e & 0xFFFFu;
	const uint4 G = DA_LOAD4(da_grass_groups, group * 32u);
	const uint4 G2 = DA_LOAD4(da_grass_groups, group * 32u + 16u);
	const int2 tile = int2(asint(G.x), asint(G.y));
	const uint level = G.z & 0xFFu;
	const uint tsize = 32u << ((G.z >> 8) & 0xFu);
	const bool tile_hidden = (e >> 31) != 0u;
	const uint keep_level = tile_hidden ? max(level, G2.x & 0xFFu) : level;
	// (The records the select kernel found the lane may keep stand for the tile's flags.)
	const uint chan = (e >> 28) & 7u;
	const uint lane = (G.w & 0xFFFFu) + ((e >> 16) & 63u);
	const int2 g = grass_lattice_point(tile, level, tsize, lane);
	const uint seed = grass_seed(g, 0x6A09E667u);
	float h[16];
	grass_lane_hashes(seed, h);
	const float2 xz = grass_lane_xz(g, h[0], h[1]);
	uint slot = 0u;
	grass_slot_index(xz, slot);
	uint4 S = uint4(0u, 0u, 0u, 0u);
	if (alive)
		S = DA_LOAD4(da_grass_slots, slot * 16u);
	const uint p = (e >> 22) & 63u;
	uint comm = 0u, picked = 0u;
	grass_palette(S, xz, seed, comm, picked);
	const uint c = max(comm, 1u) - 1u;
	const float hemi = float((S.y >> 16) & 15u) / 15.0f;

	// ---- The blade -----------------------------------------------------------------------------------
	grass_lane L = (grass_lane)0;
	grass_lane_bed(L, S, picked);
	[branch] if (alive)
		grass_evaluate(L, g, seed, h, xz, p, c, hemi, keep_level, chan);

	// ---- Bins (the single kernel's) -------------------------------------------------------------------
	const uint lod = L.d < da_grass_lod.x ? 0u : (L.d < da_grass_lod.y ? 1u : 2u);
	uint bin_v = GRASS_VIEW_BINS - 1u;
	{
		const uint first = lod == 0u ? GRASS_BIN_LOD0 : (lod == 1u ? GRASS_BIN_LOD1 : GRASS_BIN_LOD2);
		const uint last = lod == 0u ? GRASS_BIN_LOD1 - 1u : (lod == 1u ? GRASS_BIN_LOD2 - 1u : GRASS_VIEW_BINS - 1u);
		bin_v = last;
		for (uint b = last; b > first; --b)
		{
			if (L.d < grass_bin_far(b - 1u))
				bin_v = b - 1u;
		}
		if (lod == 0u && L.cut)
			bin_v = GRASS_BIN_SHORT;
	}
	const uint cauline_v = L.rec_v ? L.cauline : 0u;
	const uint cauline_n = (L.rec_n && (!L.forb || L.d < 0.5f * da_grass_lod.x)) ? L.cauline : 0u;
	grass_basal_rec BR[GRASS_BASAL_MAX];
	uint basal_v = 0u;
	[loop] for (uint bk = 0; bk < L.basal; ++bk)
	{
		grass_basal_rec r;
		if (grass_basal(L, bk, p, r))
		{
			BR[basal_v] = r;
			++basal_v;
		}
	}
	const uint litter_v = L.litter;
	const uint extra_v = cauline_v + basal_v + litter_v;
	// The short leaves of a near lane are the short bin's. A middle or a far lane keeps them with its own record - but
	// a middle lane's stem that carries leaves and nothing else: those are a few pixels long there, a triangle each.
	const uint bin_x = lod == 0u ? GRASS_BIN_SHORT
		: ((lod == 1u && cauline_v != 0u && basal_v + litter_v == 0u) ? GRASS_BIN_SHORT3 : bin_v);
	const bool split = bin_x != bin_v && extra_v != 0u;
	const bool head_v = L.headed && L.rec_v && lod < 2u;
	const bool head_n = L.headed && L.rec_n;
	const uint bin_h = lod == 0u ? GRASS_BIN_HEAD0 : (L.d < 0.5f * (da_grass_lod.x + da_grass_lod.y) ? GRASS_BIN_HEAD1 : GRASS_BIN_HEAD1 + 1u);
	// The middle cascade's casters from da_grass_copy_sh.x on stand for several blades each.
	const uint bin_m = L.d >= da_grass_copy_sh.x ? GRASS_BIN_SH_MID_X : GRASS_BIN_SH_MID;
	const uint n_main = split ? 1u : 1u + extra_v;

	// ---- The records' places: per wave and bin, one atomic -------------------------------------------
	// (A lane asks each bin for at most one run: its view record with or without its extras, the extras' own run in the
	// short bin or the stem leaves' one, its near and middle casters, its two heads.)
	uint pos_v = 0u, pos_x = 0u, pos_n = 0u, pos_m = 0u, pos_h = 0u, pos_hn = 0u;
	[unroll] for (uint b = 0; b < GRASS_NBINS; ++b)
	{
		uint want = 0u;
		if (L.rec_v && b == bin_v)
			want = n_main;
		if (L.rec_v && split && b == bin_x)
			want = extra_v;
		if (L.rec_n && b == GRASS_BIN_SH_NEAR)
			want = 1u + cauline_n;
		if (L.rec_m && b == bin_m)
			want = 1u;
		if (head_v && b == bin_h)
			want = 1u;
		if (head_n && b == GRASS_BIN_HEAD_SH)
			want = 1u;
		const uint total = WaveActiveSum(want);
		const uint before = WavePrefixSum(want);
		uint first = 0u;
		[branch] if (total != 0u)
		{
			if (WaveIsFirstLane())
				da_grass_counts.InterlockedAdd(b * 4u, total, first);
			first = WaveReadLaneFirst(first);
		}
		const uint pos = first + before;
		pos_v = b == bin_v ? pos : pos_v;
		pos_x = b == bin_x && split ? pos : pos_x;
		pos_n = b == GRASS_BIN_SH_NEAR ? pos : pos_n;
		pos_m = b == bin_m ? pos : pos_m;
		pos_h = b == bin_h ? pos : pos_h;
		pos_hn = b == GRASS_BIN_HEAD_SH ? pos : pos_hn;
	}

	// ---- Records (the single kernel's, the bins' windows are capacity guards) ------------------------
	const bool head_v_fits = head_v && pos_h < grass_bin_cap(bin_h);
	const bool head_n_fits = head_n && pos_hn < grass_bin_cap(GRASS_BIN_HEAD_SH);
	const uint flags_all = L.flags;
	const uint flags_v = head_v_fits ? flags_all : flags_all & ~GRASS_F_HEAD;
	const uint flags_n = head_n_fits ? flags_all : flags_all & ~GRASS_F_HEAD;
	uint culm_v = 0xFFFFFFFFu, culm_n = 0xFFFFFFFFu;
	uint ax = 0u;
	bool extras = false;
	L.flags = flags_v;
	if (L.rec_v)
	{
		const uint at = grass_bin_base(bin_v) + pos_v;
		ax = at + 1u;
		extras = !split;
		if (pos_v + n_main <= grass_bin_cap(bin_v))
		{
			grass_store(at, L.wv, L, hemi, L.prev);
			culm_v = at;
		}
		else
		{
			extras = false;
			if (pos_v < grass_bin_cap(bin_v))
				grass_store_void(at, grass_bin_base(bin_v) + grass_bin_cap(bin_v));
		}
		if (split)
		{
			ax = grass_bin_base(bin_x) + pos_x;
			extras = pos_x + extra_v <= grass_bin_cap(bin_x);
			if (!extras && pos_x < grass_bin_cap(bin_x))
				grass_store_void(ax, grass_bin_base(bin_x) + grass_bin_cap(bin_x));
		}
		[branch] if (extras)
		{
			[loop] for (uint bj = 0; bj < basal_v; ++bj)
				grass_store_basal(ax + cauline_v + bj, BR[bj], L, p, hemi);
			[loop] for (uint lj = 0; lj < litter_v; ++lj)
			{
				grass_shape ls;
				float3 lr;
				uint lf;
				grass_litter(L, lj, ls, lr, lf);
				grass_store_litter(ax + cauline_v + basal_v + lj, ls, lr, lf, L, hemi);
			}
		}
	}
	grass_store_cauline_wave(L.rec_v && extras, ax, cauline_v, L.wv, L, flags_v, p, hemi, true);
	L.flags = flags_n;
	uint at_n = 0u;
	bool near_fits = false;
	if (L.rec_n)
	{
		at_n = grass_bin_base(GRASS_BIN_SH_NEAR) + pos_n;
		near_fits = pos_n + 1u + cauline_n <= grass_bin_cap(GRASS_BIN_SH_NEAR);
		if (near_fits)
		{
			grass_store(at_n, L.wn, L, hemi, L.cur);
			culm_n = at_n;
		}
		else if (pos_n < grass_bin_cap(GRASS_BIN_SH_NEAR))
			grass_store_void(at_n, grass_bin_base(GRASS_BIN_SH_NEAR) + grass_bin_cap(GRASS_BIN_SH_NEAR));
	}
	grass_store_cauline_wave(L.rec_n && near_fits, at_n + 1u, cauline_n, L.wn, L, flags_n, p, hemi, false);
	L.flags = flags_all & ~GRASS_F_HEAD;
	if (L.rec_m && pos_m < grass_bin_cap(bin_m))
		grass_store(grass_bin_base(bin_m) + pos_m, L.wm, L, hemi, L.cur);

	const uint head_bits = L.head_type | ((L.thatch ? 1u : 0u) << 4) | ((seed >> 16) << 16);
	if (head_v_fits)
		DA_STORE4(da_grass_heads, (grass_bin_base(bin_h) + pos_h) * GRASS_HEAD_REC, uint4(culm_v, head_bits, grass_pack_h2(L.head_len * L.wv.y, L.head_w * L.wv.x * L.wv.y), grass_pack_h2(L.stage, L.hc)));
	if (head_n_fits)
		DA_STORE4(da_grass_heads, (grass_bin_base(GRASS_BIN_HEAD_SH) + pos_hn) * GRASS_HEAD_REC, uint4(culm_n, head_bits, grass_pack_h2(L.head_len * L.wn.y, L.head_w * L.wn.x * L.wn.y), grass_pack_h2(L.stage, L.hc)));
}
#endif
