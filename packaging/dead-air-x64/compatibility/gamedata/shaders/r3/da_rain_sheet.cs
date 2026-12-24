#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The drops, the flakes, the blowing snow and the splash crowns round the camera (Layers/Vulkan/Render/
// da_rain_sheet.cpp, docs/dead-air/WEATHER.md). None of them has a memory: its number and the way its bucket has fallen
// so far give the place of one, and the rain's map of the sky (r3_R_rain.cpp) says whether it could get there.

#include "common.h"
#include "da_snow_common.h"
#include "da_wind_air.h"

#define RS_BUCKETS	32u
#define RS_RAIN		0u
#define RS_FLAKE	1u
#define RS_BLOWN	2u
#define RS_CROWN	3u

// 32 bytes a bucket, RS_BUCKETS a class: how far it was carried (xz, m), how much of a cycle it has gone and the whole
// cycles before; its velocity (m/s).
ByteAddressBuffer	da_rs_buckets	: register(t0);
RWByteAddressBuffer	u_rain_args		: register(u0);	// three indexed draws: streaks, flakes, crowns
RWByteAddressBuffer	u_rain_rows		: register(u1);	// 32 bytes each, a section a draw
Texture2D<float>	s_rain_cover;

uniform float4	da_rs_eye;			// xyz the eye, w the sheet's radius (m)
uniform float4	da_rs_first;		// the numbers the classes end at
// A class: x the foot of its window over the eye (m), y the window's height (m), z the side of its tile (m), w the
// column over the eye it is born in (m).
uniform float4	da_rs_class[4];
uniform float4	da_rs_look;			// x a streak's length (s of its fall), y streaks' alpha, z flakes', w crowns'
uniform float4	da_rs_room;			// x rows of a section of quads, y of the crowns, z the time (s), w 1 / the speed a drop falls at (s/m)
uniform float4	da_rs_planes[6];	// the view (world): outside when dot(n, p) + d is over the radius
uniform float4	da_rs_map;			// the rain's map: xy its middle (world xz), z 0.5 / half its side, w the height it is seen from
uniform float4	da_rs_map2;			// x texels a side, y its depth (m), z a texel (m)

struct rs_bucket
{
	float3	v;
	float2	carried;
	float	phase;
	int		cycle;
};

rs_bucket	rs_load	(uint c, uint i)
{
	const uint at = (c * RS_BUCKETS + (i & (RS_BUCKETS - 1u))) * 32u;
	const uint4 a = da_rs_buckets.Load4(at);
	rs_bucket B;
	B.carried = asfloat(a.xy);
	B.phase = asfloat(a.z);
	B.cycle = asint(a.w);
	B.v = asfloat(da_rs_buckets.Load3(at + 16u));
	return B;
}

float3	rs_hash	(uint a, int b, uint c)
{
	uint3 v = uint3(a, uint(b), c) * 1664525u + 1013904223u;
	v.x += v.y * v.z;
	v.y += v.z * v.x;
	v.z += v.x * v.y;
	v ^= v >> 16u;
	v.x += v.y * v.z;
	v.y += v.z * v.x;
	v.z += v.x * v.y;
	return float3(v >> 8u) * (1.0f / 16777216.0f);
}

// The height of whatever stops a drop at xz; far below the world past the map.
float	rs_cover	(float2 xz)
{
	const float2 uv = float2(0.5f, 0.5f) + (xz - da_rs_map.xy) * float2(da_rs_map.z, -da_rs_map.z);
	[branch] if (any(uv != saturate(uv)))
		return -1e6f;
	const int2 t = min(int2(uv * da_rs_map2.x), int(da_rs_map2.x) - 1);
	return da_rs_map.w - s_rain_cover.Load(int3(t, 0)) * da_rs_map2.y;
}

bool	rs_seen	(float3 p, float r)
{
	for (uint i = 0u; i < 6u; ++i)
		if (dot(da_rs_planes[i].xyz, p) + da_rs_planes[i].w > r)
			return false;
	return true;
}

// Whether the way to p along d, from `rise` metres higher, is free. The spots are thickest near p, where a roof's edge
// is a step away, and lie a share (jit) of their distance off for every drop.
bool	rs_open	(float3 p, float3 d, float rise, float jit)
{
	const float3 up = d * (rise / min(d.y, -1e-3f));
	for (uint i = 0u; i < 8u; ++i)
	{
		const float t = (float(i) + jit) * 0.125f;
		const float3 q = p + up * (t * t);
		if (q.y < rs_cover(q.xz))
			return false;
	}
	return true;
}

void	rs_put	(uint section, uint row, uint4 a, uint4 b)
{
	const uint at = (section * uint(da_rs_room.x) + row) * 32u;
	u_rain_rows.Store4(at, a);
	u_rain_rows.Store4(at + 16u, b);
}

// How long what falls goes along with the air a local source moves before it is let go, s.
#define RS_WALK_RAIN	0.35f
#define RS_WALK_FLAKE	1.2f

// Where the air of a blast, a rotor or a vortex has taken a drop from its place p: every one goes along with it for a
// walk of its own, over and over, unseen as it sets out and as it is let go (shown).
float3	rs_aside	(float3 p, float3 air, float walk, float phase, out float shown)
{
	const float way = frac(da_rs_room.z / walk + phase);
	shown = lerp(1.0f, saturate(6.0f * way * (1.0f - way)), saturate(length(air) * 0.5f));
	return da_wind_air_walk(p, way * walk, 4u) - p;
}

// A quad's row. A full section takes no more: whoever finds it so takes his count back.
void	rs_quad	(uint section, float3 p, float alpha, float4 own)
{
	uint was;
	u_rain_args.InterlockedAdd(section * 20u, 6u, was);
	[branch] if (was >= uint(da_rs_room.x) * 6u)
	{
		u_rain_args.InterlockedAdd(section * 20u, uint(-6), was);
		return;
	}
	rs_put(section, was / 6u, asuint(float4(p, alpha)), asuint(own));
}

void	rs_fall	(uint c, uint i)
{
	const float4 K = da_rs_class[c];
	const rs_bucket B = rs_load(c, i);
	const float3 own = rs_hash(i, 0, c + 16u);
	// The window follows the eye and a drop falls through it over and over: the cycle, counted in the world and not in
	// the window, gives every pass a place of its own.
	const float a = own.x - B.phase - (da_rs_eye.y + K.x) / K.y;
	const int cycle = int(floor(a)) - B.cycle;
	const float over = K.x + frac(a) * K.y;
	const float3 at = rs_hash(i, cycle, c);

	// Born at any height of its column, it is there from its birth on.
	const bool blown = c == RS_BLOWN;
	const float foot = blown ? 1.2f * lerp(0.4f, 1.2f, own.y) : 0.0f;
	if (at.z * K.w > K.w - max(over + foot, 0.0f))
		return;

	// The tile is wrapped where the drop's line crosses the height of the eye, so the sheet stands round the camera at
	// any slant. A level stream never gets there: it is wrapped where it is.
	const float2 slope = blown ? float2(0.0f, 0.0f) : B.v.xz / max(-B.v.y, 0.05f);
	float2 rel = at.xy * K.z + B.carried + slope * over - da_rs_eye.xz;
	rel -= K.z * round(rel / K.z);
	if (dot(rel, rel) > 0.25f * K.z * K.z)
		return;
	rel -= slope * over;
	float3 P = da_rs_eye.xyz + float3(rel.x, over, rel.y);

	const float speed = max(length(B.v), 0.05f);
	const float3 D = B.v / speed;
	const float R = da_rs_eye.w;

	const float3 air = da_wind_air_at(P);
	float3 aside = float3(0.0f, 0.0f, 0.0f);
	float shown = 1.0f;
	const bool stirred = dot(air, air) > 0.01f;
	[branch] if (stirred)
	{
		aside = rs_aside(P, air, c == RS_RAIN ? RS_WALK_RAIN : RS_WALK_FLAKE, rs_hash(i, 2, c + 16u).x, shown);
		P += aside;
	}

	float alpha;
	float4 row;
	[branch] if (c == RS_RAIN)
	{
		const float len = da_rs_look.x * speed;
		// (A streak is drawn faster than a drop falls, and so is what the air gives it, up to a slant of some 45 degrees.)
		float3 along = D;
		[branch] if (stirred)
			along = normalize(B.v + air * (speed * min(da_rs_room.w, 0.95f / length(air))));
		const float3 mid = P - along * (0.5f * len);
		if (!rs_seen(mid, 0.5f * len))
			return;
		// A far streak is thinner than a pixel, one seen along its own axis is a glint, and no two are alike.
		const float3 way = mid - da_rs_eye.xyz;
		const float dist = length(way);
		alpha = da_rs_look.y * (1.0f - clamp((dist - 0.45f * R) / max(0.75f * R, 1.0f), 0.0f, 0.85f));
		alpha *= 0.30f + 0.70f * length(cross(way / max(dist, 0.01f), along));
		alpha *= 0.65f + 0.35f * own.y;
		// (The sign: which way round the texture lies.)
		row = float4(along, own.z < 0.5f ? len : -len);
	}
	else
	{
		// The swing is level and elliptic, so no two side by side move in step.
		const float3 way_of = rs_hash(i, 1, c + 16u);
		const float amp = blown ? lerp(0.02f, 0.08f, way_of.x) : lerp(0.05f, 0.20f, way_of.x);
		const float rate = blown ? lerp(3.0f, 7.0f, way_of.y) : lerp(1.0f, 3.0f, way_of.y);
		const float turn = own.z * 6.2831853f;
		const float ph = turn + rate * da_rs_room.z;
		P.x += sin(ph) * amp;
		P.z += cos(ph * 0.71f + turn) * amp * 0.7f;
		const float half_w = lerp(0.011f, 0.022f, way_of.z) * (blown ? lerp(0.6f, 0.7f, way_of.z) : 1.0f);
		if (!rs_seen(P, half_w * 1.5f))
			return;
		const float dist = distance(P, da_rs_eye.xyz);
		alpha = da_rs_look.z * (1.0f - saturate((dist - 0.35f * R) / max(0.65f * R, 1.0f)));
		// One that brushes the lens would fill the picture with a soft blob.
		alpha *= saturate((dist - 0.15f) / 0.35f) * (0.7f + 0.3f * own.y);
		row = float4(half_w, 0.0f, 0.0f, 0.0f);
	}
	alpha *= shown;
	if (alpha <= 0.004f)
		return;

	bool flowing, inside;
	const float4 water = da_sn_water(P.xz, flowing, inside);
	if (P.y < rs_cover(P.xz) || (water.y > 0.5f && P.y < water.x) ||
		!rs_open(P - aside, D, max(K.w - foot - over, 0.0f), own.z))
		return;
	rs_quad(c == RS_RAIN ? 0u : 1u, P, min(alpha, 1.0f), row);
}

void	rs_splash	(uint i)
{
	const float side = da_rs_class[RS_CROWN].z;
	const rs_bucket B = rs_load(RS_CROWN, i);
	const float3 own = rs_hash(i, 0, RS_CROWN + 16u);
	const float a = own.x + B.phase;
	const int cycle = int(floor(a)) + B.cycle;
	const float age = frac(a);
	const float3 at = rs_hash(i, cycle, RS_CROWN);
	float2 rel = at.xy * side - da_rs_eye.xz;
	rel -= side * round(rel / side);
	if (dot(rel, rel) > 0.25f * side * side)
		return;

	float3 P;
	P.xz = da_rs_eye.xz + rel;
	P.y = rs_cover(P.xz);
	if (P.y < da_rs_eye.y + da_rs_class[RS_CROWN].x || !rs_seen(P, 0.4f))
		return;

	// The surface under it, by the nearer of the two neighbours each way: at an edge the other one is a storey lower.
	const float t = da_rs_map2.z;
	const float2 lo = P.y - float2(rs_cover(P.xz - float2(t, 0.0f)), rs_cover(P.xz - float2(0.0f, t)));
	const float2 hi = float2(rs_cover(P.xz + float2(t, 0.0f)), rs_cover(P.xz + float2(0.0f, t))) - P.y;
	float2 tilt = select(abs(lo) < abs(hi), lo, hi) / t;
	const float2 texel = (P.xz - da_rs_map.xy) / t;
	const float land = P.y + dot(tilt, (frac(texel) - 0.5f) * t);

	bool flowing, inside;
	const float4 water = da_sn_water(P.xz, flowing, inside);
	[branch] if (water.y > 0.5f && P.y < water.x + 0.25f)
	{
		// Water takes a ring and not a crown (the ripple field and the water's own normals); ice is hard ground.
		if (da_sn_ice_at(P.xz).x < 0.5f)
			return;
		P.y = max(P.y, water.x);
		tilt = 0.0f;
	}
	else
		P.y = land;
	// It runs off a steep face, and soaks into snow.
	const float3 n = normalize(float3(-tilt.x, 1.0f, -tilt.y));
	if (n.y < 0.35f || da_snow_depth(P.xz) > 0.01f)
		return;
	// (Off the surface by what the slope climbs in a texel.)
	if (!rs_open(P + float3(0.0f, 0.05f + t * length(tilt), 0.0f), normalize(B.v), da_rs_class[RS_CROWN].w, own.z))
		return;

	// The sheet of water thrown out of the impact spreads as the root of the time and falls back. One under the player's
	// own boots is a few centimetres: from half a metre it reads as a blob of light.
	const float near = saturate((distance(P, da_rs_eye.xyz) - 0.6f) / 2.4f);
	const float scale = lerp(0.70f, 1.35f, at.z) * (0.25f + 0.75f * sqrt(age)) * near;
	const float alpha = da_rs_look.w * (1.0f - age * age);
	if (scale <= 0.01f || alpha <= 0.004f)
		return;
	uint was;
	u_rain_args.InterlockedAdd(44u, 1u, was);
	[branch] if (was >= uint(da_rs_room.y))
	{
		u_rain_args.InterlockedAdd(44u, uint(-1), was);
		return;
	}
	rs_put(2u, was, asuint(float4(P, alpha)), asuint(float4(n.xz, rs_hash(i, cycle, 7u).x * 6.2831853f, scale)));
}

[numthreads(64, 1, 1)]
void	main	(uint id : SV_DispatchThreadID)
{
	const uint4 first = uint4(da_rs_first);
	[branch] if (id < first.z)
	{
		const uint c = id < first.x ? RS_RAIN : (id < first.y ? RS_FLAKE : RS_BLOWN);
		rs_fall(c, id - (c == RS_RAIN ? 0u : (c == RS_FLAKE ? first.x : first.y)));
	}
	else if (id < first.w)
		rs_splash(id - first.z);
}
