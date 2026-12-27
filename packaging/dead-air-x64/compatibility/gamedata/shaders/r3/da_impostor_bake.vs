#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The viewport's four corners.

float4	main	(uint vertex_id : SV_VertexID) : SV_Position
{
	return float4(vertex_id & 1u ? 1.0f : -1.0f, vertex_id & 2u ? -1.0f : 1.0f, 0.0f, 1.0f);
}
