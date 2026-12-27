#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The upgraded trees' and bushes' far billboards (da_trees.cpp cards_upload, docs/dead-air/TREES.md "The billboards"):
// a plant's card shows its two views nearest the eye's at once, as the stock billboards do (lod.vs). Its crown sways with
// the field, the heading and the waveform of the trunks (da_trees.cpp trunk_push); its root stands still. The frame's
// snow on the plants goes with it (da_shrub_snow.h): da_tree_lod.ps puts it in place of the bake's.

#include "common.h"
#include "da_wind_field.h"
#include "da_shrub_snow.h"

// A card: its picture's top left corner in the world, w the hemisphere light; the way across the picture, w its two views'
// cells of the atlas, 16 bits each; the way down it, w its alpha and the second view's share, 16 bits each.
ByteAddressBuffer	da_tree_cards		: register(t0);
uniform float4		wind, wave;
uniform float4		da_tree_card;		// x the frame's cards, y a cell's side (texels)
uniform float4		da_tree_card_atlas;	// xy one over the atlas's size, z the cells in its row

struct vf
{
	float3	Pe			: TEXCOORD0;
	float2	tc0			: TEXCOORD1;
	float2	tc1			: TEXCOORD2;
	float4	af			: COLOR1;		// hemisphere light, the snow's albedo (green), alpha, factor
	float4	hpos_cur	: TEXCOORD7;	// motion vector (da_velocity.h), z the snow's albedo (red)
	float4	hpos_prev	: TEXCOORD8;	// the same, z the snow's albedo (blue)
	float4	hpos		: SV_Position;
};

vf	main	(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
	vf o;
	const uint card = iid * 64u + (vid >> 2);
	if (card >= uint(da_tree_card.x + 0.5f))
	{
		o.Pe = float3(0.0f, 0.0f, 0.0f);
		o.tc0 = o.tc1 = float2(0.0f, 0.0f);
		o.af = o.hpos_cur = o.hpos_prev = float4(0.0f, 0.0f, 0.0f, 0.0f);
		o.hpos = float4(0.0f, 0.0f, 0.0f, 1.0f);
		return o;
	}
	const float4 r0 = asfloat(da_tree_cards.Load4(card * 48u)), r1 = asfloat(da_tree_cards.Load4(card * 48u + 16u)),
		r2 = asfloat(da_tree_cards.Load4(card * 48u + 32u));
	const uint cells = asuint(r1.w), af = asuint(r2.w);
	const uint2 cell = uint2(cells & 0xFFFFu, cells >> 16);
	const float side_px = da_tree_card.y, gutter = side_px / 16.0f, texels = side_px - 2.0f * gutter;

	// The vertex's place on the card.
	const float u = float(vid & 1u), v = float((vid >> 1) & 1u);
	float3 p = r0.xyz + r1.xyz * u + r2.xyz * v;

	// The crown's lean with the wind, taken at the root for the whole card, less and less down to it.
	[branch] if (dot(wind.xz, wind.xz) > 0.0f)
	{
		const float3 root = r0.xyz + 0.5f * r1.xyz + r2.xyz;
		const float H = length(r2.xyz);
		const float3 flow = da_wind_field_eval(root.xz);
		const float2 wdir = da_wind_local_dir(wind.xz, flow.z);
		const float mean = 0.45f + 0.35f * saturate(da_wind_field.z);
		const float dp = mean + (1.0f - mean) * da_sway(wave.w * (0.82f + 0.42f * da_wf_hash(root.xz * 0.37f)) + dot(root, wave.xyz));
		float2 lean = wdir * (H * (dp * flow.x + flow.y * 0.5f));
		const float len = length(lean), most = H * da_trunk_bend_share(H);
		[branch] if (len > 0.001f)
			lean *= most * tanh(len / most) / len;
		p.xz += lean * (1.0f - v);
	}

	const float4 pos = float4(p, 1.0f);
	o.hpos = mul(m_VP, pos);
	// The camera's motion only: the card's own sway is small this far out.
	o.hpos_cur = mul(m_VP_nojit, pos);
	o.hpos_prev = mul(m_VP_prev, pos);
	const float3 snow = shrub_snow_albedo(false);
	o.hpos_cur.z = snow.r;
	o.hpos_prev.z = snow.b;
	o.Pe = mul(m_V, pos).xyz;
	const uint row = uint(da_tree_card_atlas.z + 0.5f);
	const float2 at = gutter + float2(u, v) * texels;
	o.tc0 = (float2(cell.x % row, cell.x / row) * side_px + at) * da_tree_card_atlas.xy;
	o.tc1 = (float2(cell.y % row, cell.y / row) * side_px + at) * da_tree_card_atlas.xy;
	o.af = float4(r0.w, snow.g, float(af & 0xFFFFu) / 65535.0f, float(af >> 16) / 65535.0f);
	return o;
}
FXVS;
