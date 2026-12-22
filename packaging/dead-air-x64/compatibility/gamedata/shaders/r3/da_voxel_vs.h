#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The voxel terrain's chunks: every chunk of a pass in one indirect call, each draw its record. A vertex slides onto the
// next level's surface as its distance nears the level's end, so chunks of two levels meet without a seam or a pop; the
// shadow maps draw the very surface the view does.

#include "common.h"
#include "da_velocity.h"
#include "da_voxel_common.h"

ByteAddressBuffer	da_voxel_v		: register(t1);	// 24 bytes a vertex (xrVoxel.h vox_vertex)
DA_RAW(da_voxel_rec, t2);							// 32 bytes a draw: the corner and the unit (m), the first vertex, the
													// morph's start (m) and 1 / its length, the level
// x the pass's first record, yz the eye's place (world x and z), w the square of its height over the field.
uniform float4	da_voxel_draw;

struct v2p_voxel
{
	float4	hpos_cur	: TEXCOORD0;
	float4	hpos_prev	: TEXCOORD1;
	float4	pv_sky		: TEXCOORD2;	// view space; the open share of the sky
	float3	pw			: TEXCOORD3;
	float3	nw			: TEXCOORD4;
	float2	bary		: TEXCOORD5;	// the weights of the triangle's second and third corner's materials
	nointerpolation uint	mats	: TEXCOORD6;	// of the corners, a byte each; 255: the surface's map says it
	float4	hpos		: SV_Position;
};

struct voxel_vtx
{
	float3	p;
	float3	n;
	float	sky;
	uint	mats, corner;
};

voxel_vtx	voxel_load	(uint vid, uint draw)
{
	const uint at = (asuint(da_voxel_draw.x) + draw) * 32u;
	const uint4 a = DA_LOAD4(da_voxel_rec, at), b = DA_LOAD4(da_voxel_rec, at + 16u);
	const uint v = (b.x + vid) * 24u;
	const uint4 w = da_voxel_v.Load4(v);
	const uint2 w2 = da_voxel_v.Load2(v + 16u);

	const int3 p = int3(int(w.x) << 16, int(w.x), int(w.y) << 16) >> 16;
	const int3 m = int3(int(w.z) << 16, int(w.z), int(w.w) << 16) >> 16;
	const float unit = asfloat(a.w);
	const float3 base = asfloat(a.xyz);
	voxel_vtx V;
	V.p = base + float3(p) * unit;
	const float2 d = V.p.xz - da_voxel_draw.yz;
	const float k = saturate((sqrt(dot(d, d) + da_voxel_draw.w) - asfloat(b.y)) * asfloat(b.z));
	V.p = lerp(V.p, base + float3(m) * unit, k);
	const int4 n = int4(int(w2.x) << 24, int(w2.x) << 16, int(w2.x) << 8, int(w2.x)) >> 24;
	V.n = lerp(voxel_oct(n.xy), voxel_oct(n.zw), k);
	V.sky = lerp(float((w.y >> 16) & 0xFFu), float(w.y >> 24), k) / 255.0f;
	V.corner = w.w >> 16;
	V.mats = w2.y & 0xFFFFFFu;
	return V;
}
