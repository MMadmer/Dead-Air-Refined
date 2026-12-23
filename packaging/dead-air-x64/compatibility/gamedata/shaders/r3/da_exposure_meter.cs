#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "common.h"

//	phase_exposure (r4_rendertarget_phase_exposure.cpp): the exposed light of the sky and combine_1 (the second output of
//	tonemap(), a seventh of it) as a small picture, and the mean luminance of each 8x8 block of that picture.

// kPicture of the phase.
#define DA_METER_PICTURE	256.0f

// Twice the mean light, which saturates at an exposed 3.5; its sum over the threshold.
RWTexture2D<unorm float4> u_picture : register(u0);
RWTexture2D<float> u_meter : register(u1);

// x: r2_ls_bloom_threshold.
uniform float4 da_meter;

groupshared float g_luma[64];

[numthreads(8, 8, 1)]
void main(uint3 pixel : SV_DispatchThreadID, uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
	float3 light = 0.0f;
	[unroll]
	for (uint i = 0; i < 4; ++i)
	{
		const float2 at = float2(pixel.xy) + 0.25f + 0.5f * float2(i & 1, i >> 1);
		light += s_image.SampleLevel(smp_rtlinear, at / DA_METER_PICTURE, 0).rgb;
	}
	light *= 0.5f;
	u_picture[pixel.xy] = float4(light, dot(light, 1.0f) - da_meter.x);

	g_luma[index] = dot(saturate(light), LUMINANCE_VECTOR * def_hdr);
	GroupMemoryBarrierWithGroupSync();
	if (index == 0)
	{
		float sum = 0.0f;
		for (uint k = 0; k < 64; ++k)
			sum += g_luma[k];
		u_meter[group.xy] = sum / 64.0f;
	}
}
