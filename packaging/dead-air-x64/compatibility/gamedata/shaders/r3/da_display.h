#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The end of the picture (combine_2_aa.ps, combine_2_naa.ps).
#ifndef DA_DISPLAY_H
#define DA_DISPLAY_H

// 128x128, two independent tiles of blue noise (gtao_noise.h).
Texture2D<float2> s_blue_noise;

// Two uniform numbers summed are triangular noise of one code each way: the 8-bit target's rounding error is then
// the same whatever the colour, and a smooth gradient has no steps. Blue noise keeps the grain in the finest detail.
float3 da_display_dither(float3 c, float2 pixel)
{
	const float2 n = s_blue_noise.Load(int3(uint2(pixel) & 127u, 0));
	return c + (n.x + n.y - 1.0f) * (1.0f / 255.0f);
}

#endif // DA_DISPLAY_H
