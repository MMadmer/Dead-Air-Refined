#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The voxel terrain in the G-buffer (da_voxel_vs.h).

#include "da_voxel_vs.h"

v2p_voxel	main	(uint vid : SV_VertexID, [[vk::builtin("DrawIndex")]] uint draw : VOXELDRAW)
{
	const voxel_vtx V = voxel_load(vid, draw);
	v2p_voxel O;
	const float4 P = float4(V.p, 1.0f);
	O.hpos = mul(m_VP, P);
	O.hpos_cur = mul(m_VP_nojit, P);
	O.hpos_prev = mul(m_VP_prev, P);
	O.pv_sky = float4(mul(m_V, P).xyz, V.sky);
	O.pw = V.p;
	O.nw = V.n;
	O.bary = float2(V.corner == 1u ? 1.0f : 0.0f, V.corner == 2u ? 1.0f : 0.0f);
	O.mats = V.mats;
	return O;
}
