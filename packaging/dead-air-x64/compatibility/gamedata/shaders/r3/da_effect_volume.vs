#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rectangle of the picture a volume is in.
#include "common.h"

uniform float4 da_volume_quad;	// in the clip space

float4 main(uint number : SV_VertexID) : SV_Position
{
	return float4(number & 1u ? da_volume_quad.z : da_volume_quad.x, number & 2u ? da_volume_quad.w : da_volume_quad.y, 0.0f, 1.0f);
}
