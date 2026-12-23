#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "common.h"

//	phase_exposure: one axis of the blur of the meter's picture, which combine_2 shows through a distortion that blurs.

// kBlurReach of the phase.
#define DA_BLUR_REACH	14

RWTexture2D<unorm float4> u_picture : register(u0);

// The weights of the texels 0 to DA_BLUR_REACH away; the last component is 1 along y.
uniform float4 da_blur_kernel[4];

[numthreads(8, 8, 1)]
void main(uint3 pixel : SV_DispatchThreadID)
{
	uint2 size;
	s_bloom.GetDimensions(size.x, size.y);
	const int2 axis = da_blur_kernel[3].w > 0.5f ? int2(0, 1) : int2(1, 0);
	float4 sum = 0.0f;
	for (int i = -DA_BLUR_REACH; i <= DA_BLUR_REACH; ++i)
	{
		const uint away = abs(i);
		const int2 at = clamp(int2(pixel.xy) + axis * i, 0, int2(size) - 1);
		sum += s_bloom.Load(int3(at, 0)) * da_blur_kernel[away >> 2][away & 3];
	}
	u_picture[pixel.xy] = sum;
}
