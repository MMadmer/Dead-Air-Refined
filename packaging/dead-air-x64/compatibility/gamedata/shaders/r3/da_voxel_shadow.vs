#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The voxel terrain in the shadow maps and the rain's, depth only (da_voxel_vs.h).

#include "da_voxel_vs.h"

float4	main	(uint vid : SV_VertexID, [[vk::builtin("DrawIndex")]] uint draw : VOXELDRAW) : SV_Position
{
	return mul(m_WVP, float4(voxel_load(vid, draw).p, 1.0f));
}
