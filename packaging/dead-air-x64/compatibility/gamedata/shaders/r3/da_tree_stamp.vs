#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A plant's shadow in a sun cascade as a card (da_trees.cpp stamps_draw, docs/dead-air/TREES.md "Shadows as cards"): the
// upright plane through its trunk that faces the sun's side, with the two pictures of the template's shadow nearest that
// side. The card stands in the map where the plant's mesh would: the plane is the model's own, so that a leaning, a
// stretched or a mirrored plant's shadow is its own too. Its trunk sways as the mesh's does.

#include "common.h"
#include "da_shrub_common.h"
#include "da_tree_stamp.h"

ByteAddressBuffer	da_tree_stamp_items	: register(t7);	// the cards: the plant's record; its template, from bit 16 on the share of its shadow
ByteAddressBuffer	da_tree_stamp_table	: register(t8);	// the templates: the pictures' reach, low and high (model metres), first tile
uniform float4		da_tree_stamp;	// x the cascade's cards, y its first

// What a crown lit from the sun's side keeps clear of its own picture, which was taken from a side up to a sector off
// (m); none at the ground, where the shadow must meet the trunk.
#define STAMP_BIAS		0.6f
#define STAMP_BIAS_RAMP	4.0f

struct v2p_stamp
{
	float2	at							: TEXCOORD0;	// texels of a tile
	float	depth						: TEXCOORD1;	// the plane's place in the map
	nointerpolation float	span		: TEXCOORD2;	// the reach both ways of it in the map
	nointerpolation float	share		: TEXCOORD3;	// the second picture's
	nointerpolation uint2	tile		: TEXCOORD4;
	nointerpolation float	cover		: TEXCOORD5;	// the share of its texels that casts
	float4	hpos						: SV_Position;
};

v2p_stamp	main	(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
	v2p_stamp O = (v2p_stamp)0;
	O.hpos = float4(0.0f, 0.0f, 0.0f, 1.0f);
	const uint card = iid * 64u + (vid >> 2), side = vid & 1u;
	if (card >= uint(da_tree_stamp.x + 0.5f))
		return O;
	const uint2 item = da_tree_stamp_items.Load2((uint(da_tree_stamp.y + 0.5f) + card) * 8u);
	const shrub_inst I = shrub_inst_load(item.x);
	const uint4 row = da_tree_stamp_table.Load4((item.y & 0xFFFFu) * 16u);
	const float reach = asfloat(row.x), low = asfloat(row.y), high = asfloat(row.z);

	// Towards the light: the way along which the map's two sides stand still (the map's own, not the weather's sun).
	const float3 mx = m_WVP[0].xyz, my = m_WVP[1].xyz, mz = m_WVP[2].xyz;
	float3 S = normalize(cross(mx, my));
	S *= dot(mz, S) > 0.0f ? -1.0f : 1.0f;
	const float deeper = -dot(mz, S);	// the map's depth a metre away from the light
	// ... in the model's space, and its side there.
	const float3 r0 = I.xf[0].xyz, r1 = I.xf[1].xyz, r2 = I.xf[2].xyz;
	const float3 c0 = cross(r1, r2), c1 = cross(r2, r0), c2 = cross(r0, r1);
	const float det = dot(r0, c0);
	const float3 s = (c0 * S.x + c1 * S.y + c2 * S.z) / (abs(det) > 1e-9f ? det : 1e-9f);
	const float flat_len = max(length(s.xz), 1e-4f);
	const float2 a = s.xz / flat_len;
	const float turn = frac(atan2(a.y, a.x) / 6.2831853f + 1.0f) * float(DA_STAMP_VIEWS);
	const uint view = uint(turn) % uint(DA_STAMP_VIEWS);

	const float3 across = float3(-a.y, 0.0f, a.x) * reach;
	const float v = float((vid >> 1) & 1u);
	float3 q = shrub_world(I, across * (float(side) * 2.0f - 1.0f) + float3(0.0f, lerp(high, low, v), 0.0f));
	const float h = shrub_root_height(I, q);
	[branch] if (I.tree)
		q = shrub_tree_sway(q, I, h, false, shrub_motors(I, false));
	const float4 at = mul(m_WVP, float4(q, 1.0f));

	// (A point of the mesh stands p.a off the plane in the model and p.a / flat_len metres of the world along the light.)
	const float span = reach / flat_len * deeper;
	O.at = float2(float(side) * float(DA_STAMP_W), v * float(DA_STAMP_H));
	O.depth = at.z + STAMP_BIAS * saturate(h / STAMP_BIAS_RAMP) * deeper;
	O.span = span;
	O.share = turn - floor(turn);
	O.cover = float(item.y >> 16) / 65535.0f;
	O.tile = row.w + uint2(view, (view + 1u) % uint(DA_STAMP_VIEWS));
	// The card itself is flat to the light and stands before all of the plant: a pixel's own depth is never nearer.
	const float2 ends = float2(mul(m_WVP, float4(shrub_world(I, float3(0.0f, high, 0.0f)), 1.0f)).z,
		mul(m_WVP, float4(shrub_world(I, float3(0.0f, low, 0.0f)), 1.0f)).z);
	const float slant = abs(dot(mz, shrub_world_dir(I, across)));
	O.hpos = float4(at.xy, max(min(ends.x, ends.y) - slant - span - deeper, 0.0f), 1.0f);
	return O;
}
