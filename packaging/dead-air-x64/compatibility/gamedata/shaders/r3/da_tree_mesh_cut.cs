#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The trees' SpeedTree models, the cut of the view and of the sun cascades (da_trees.cpp plans_upload, da_veg.cpp
// mesh_cut): a group a row of the cut's table - one run of the pass's items, the trees of one model at one level -, each
// lane a tree of it: outside the pass's planes by its model's bounding sphere, or in the view behind the vegetation
// stage's depth pyramid (da_hzb.h), it leaves the run. The survivors are packed
// from the run's first item of the output and the row's draws (the wood, the foliage, the flowers: their places among
// the pass's indexed draws, written by the frame's plan) take their count.

#include "common.h"
#include "da_shrub_common.h"
#define DA_HZB_SLOT t8
#include "da_hzb.h"

// A row (48 bytes): x the run's first item, y its items, z w the wood's and the foliage's draws, then the flowers' (each
// the draw's place among the pass's, ~0 none), three unused words, the model's bounding sphere (model space: centre,
// radius).
ByteAddressBuffer	da_tree_mesh_item	: register(t9);		// the view's items: the record, the word (8 bytes each)
ByteAddressBuffer	da_tree_mesh_table	: register(t10);
RWByteAddressBuffer	da_tree_mesh_out	: register(u0);		// the survivors, at their run's place
RWByteAddressBuffer	da_tree_mesh_args	: register(u1);		// the pass's indexed draws (20 bytes each)

uniform float4	da_tree_mesh_cut;			// x the first row of the pass, y its rows
uniform float4	da_tree_cut_planes[6];		// the pass's planes (world): out where dot(n, p) + w > r

// The sphere's margin for the sway of the limbs and the leaves; the trunk's own is shrub_tree_reach of the crown's top.
#define CUT_SWAY	1.1f
#define CUT_LANES	64u

groupshared uint	gs_n;

[numthreads(CUT_LANES, 1, 1)]
void	main	(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex)
{
	const uint row = uint(da_tree_mesh_cut.x + 0.5f) + gid.x;
	const uint4 R0 = da_tree_mesh_table.Load4(row * 48u);
	const uint4 R1 = da_tree_mesh_table.Load4(row * 48u + 16u);
	const float4 B = asfloat(da_tree_mesh_table.Load4(row * 48u + 32u));
	if (lane == 0u)
		gs_n = 0u;
	GroupMemoryBarrierWithGroupSync();
	for (uint k = lane; k < R0.y; k += CUT_LANES)
	{
		const uint at = (R0.x + k) * 8u;
		const uint2 it = da_tree_mesh_item.Load2(at);
		const shrub_inst I = shrub_inst_load(it.x);
		const float3x3 m = (float3x3)I.xf;
		const float3 c = mul(I.xf, float4(B.xyz, 1.0f));
		const float axis = sqrt(max(max(dot(m._m00_m10_m20, m._m00_m10_m20), dot(m._m01_m11_m21, m._m01_m11_m21)),
			dot(m._m02_m12_m22, m._m02_m12_m22)));
		const float r = B.w * axis * CUT_SWAY + shrub_tree_reach(I, shrub_root_height(I, c) + B.w * axis);
		bool in_view = true;
		[unroll] for (uint p = 0u; p < 6u; ++p)
			in_view = in_view && dot(da_tree_cut_planes[p].xyz, c) + da_tree_cut_planes[p].w <= r;
		if (in_view && !hzb_sphere_hidden(c, r))
		{
			uint slot;
			InterlockedAdd(gs_n, 1u, slot);
			da_tree_mesh_out.Store2((R0.x + slot) * 8u, it);
		}
	}
	GroupMemoryBarrierWithGroupSync();
	if (lane == 0u)
	{
		const uint draws[3] = {R0.z, R0.w, R1.x};
		[unroll] for (uint d = 0u; d < 3u; ++d)
			if (draws[d] != 0xFFFFFFFFu)
				da_tree_mesh_args.Store(draws[d] * 20u + 4u, gs_n);
	}
}
