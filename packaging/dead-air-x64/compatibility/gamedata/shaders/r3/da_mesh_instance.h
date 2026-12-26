#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Instances of models (Render/MeshCloud.h), as da_draw_record.h reads them.
#ifndef DA_MESH_INSTANCE_H
#define DA_MESH_INSTANCE_H

struct MeshInstance
{
	float4 world[3];		// rows
	float4 before[3];		// the frame before
	uint4 light;
};

// A turn by a quaternion, then the scale before it, as rows.
void rows_of(float4 turn, float3 scale, float3 pos, out float4 rows[3])
{
	const float3 q = turn.xyz;
	const float w = turn.w;
	const float3 i = float3(1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y + w * q.z), 2 * (q.x * q.z - w * q.y)) * scale.x;
	const float3 j = float3(2 * (q.x * q.y - w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z + w * q.x)) * scale.y;
	const float3 k = float3(2 * (q.x * q.z + w * q.y), 2 * (q.y * q.z - w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y)) * scale.z;
	rows[0] = float4(i.x, j.x, k.x, pos.x);
	rows[1] = float4(i.y, j.y, k.y, pos.y);
	rows[2] = float4(i.z, j.z, k.z, pos.z);
}

#endif
