#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "common.h"

//	phase_exposure: the exposure of the next frame from the mean luminance of this one, followed over time.

Texture2D<float> s_meter;	// da_exposure_meter.cs, 32x32
RWTexture2D<float> u_exposure : register(u0);

// x / (luminance * y + z) is the exposure the picture asks for, w: this frame's share of the way to it.
uniform float4 MiddleGray;
// The night vision's amplification: x - this frame's, y - against the one the previous exposure was made with.
uniform float4 da_nv_gain;

groupshared float g_luma[64];

[numthreads(8, 8, 1)]
void main(uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex)
{
	float part = 0.0f;
	[unroll]
	for (uint i = 0; i < 16; ++i)
		part += s_meter[local.xy * 4 + uint2(i & 3, i >> 2)];
	g_luma[index] = part;
	GroupMemoryBarrierWithGroupSync();
	if (index != 0)
		return;

	float luminance = 0.0f;
	for (uint k = 0; k < 64; ++k)
		luminance += g_luma[k];
	luminance /= 1024.0f;

	const float wanted = MiddleGray.x / (luminance * MiddleGray.y + MiddleGray.z);
	const float previous = s_tonemap.Load(int3(0, 0, 0)).x;
	// The device's gain is of the exposure itself: switched, it works at once and only the scene is adapted to.
	const float exposure = lerp(previous * da_nv_gain.y, wanted * da_nv_gain.x, MiddleGray.w);
	// The floor is the exposure of a mean luminance of 1.6 at the default settings (1 / (0.7 L + 0.3)): a bright wall
	// that fills the view does not darken the rest of the picture, the sky included, past it.
	u_exposure[uint2(0, 0)] = clamp(exposure, 0.7f, 20.0f * da_nv_gain.x);
}
