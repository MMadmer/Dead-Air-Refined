#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// From the scene to the display: the end of the picture, one for both final passes (combine_2_aa.ps, combine_2_naa.ps).
// combine_1 has exposed, toned and graded the scene; here come the local exposure or the night vision's tube, the light
// the lens scatters, the film curve, the vibrance, the player's gamma and the dither of the 8-bit target.
#ifndef DA_DISPLAY_H
#define DA_DISPLAY_H

#include "sweetfx.h"
#include "da_bloom.h"
#include "da_local_exposure.h"
#include "da_night_vision.h"
#include "shared\frame_constants.h"

// The brightest the scene gets before the film curve, which makes 0.804 of it: what the scene's targets hold
// (CRenderTarget::kSceneFormat). An upscaler's reconstruction overshoots it. A higher ceiling shows more of the curve's
// shoulder and needs targets that hold more.
#define DA_SCENE_CEILING	1.0f

// x = 1/gamma, y = brightness/2, z = contrast/2, w = 1 when no hardware ramp applies them (windowed, borderless).
static const float4 da_gamma = da_frame.da_gamma;

// 128x128, two independent tiles of blue noise (gtao_noise.h).
Texture2D<float2> s_blue_noise;

float3 da_display_scene(float3 c)
{
	return min(c, DA_SCENE_CEILING);
}

// The curve alone, for what is laid over the finished pixel (da_visor.h).
float3 da_display_tone(float3 c)
{
	return ACESFilm(da_nv0.x > 0.0f ? lerp(c, da_nv_phosphor(c), da_nv0.x) : c);
}

// uv: where the scene was read, screen_uv: the pixel. glow comes back as the share of it the eye sees
// past the night vision's tube.
float3 da_display(float3 scene, inout float3 glow, float2 uv, float2 screen_uv)
{
	float3 c = da_local_exposure(scene, uv);
	// The glow comes before the curve, which rolls the halo off with the light it surrounds instead of clipping it.
	[branch] if (da_nv0.x > 0.0f)
	{
		c = da_night_vision(c, glow, screen_uv);
		glow *= 1.0f - da_nv0.x;
	}
	else
		c += glow;
	c = ACESFilm(c);
	if (vibrance.x != 0)
		c = Vibrance(c, vibrance.x + 1);
	return c;
}

// The curve CGammaControl::GenLUT builds for the hardware ramp; at 1/1/1 the identity.
float3 da_display_gamma(float3 c)
{
	[branch] if (da_gamma.w < 0.5f)
		return c;
	const float brightness = da_gamma.y, contrast = da_gamma.z;
	return (contrast + 0.5f) * pow(max(c, 0.0f), da_gamma.x) + (brightness - 0.5f) * 0.5f - contrast * 0.5f + 0.25f;
}

// Two uniform numbers summed are triangular noise of one code each way: the 8-bit target's rounding error is then
// the same whatever the colour, and a smooth gradient has no steps. Blue noise keeps the grain in the finest detail.
float3 da_display_dither(float3 c, float2 pixel)
{
	const float2 n = s_blue_noise.Load(int3(uint2(pixel) & 127u, 0));
	return c + (n.x + n.y - 1.0f) * (1.0f / 255.0f);
}

#endif // DA_DISPLAY_H
