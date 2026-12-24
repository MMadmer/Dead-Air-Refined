#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The output transform: from the scene's linear, exposed light to the display, one for both final passes
// (combine_2_aa.ps, combine_2_naa.ps). The tone curve and the grade (da_tone.h), the local exposure or the night
// vision's tube, the light the lens scatters, the film curve, the vibrance, the highlights of an HDR output
// (da_output.h), the player's gamma and the dither of the 8-bit target. docs/dead-air/OUTPUT_TRANSFORM.md.
#ifndef DA_DISPLAY_H
#define DA_DISPLAY_H

#include "sweetfx.h"
#include "da_bloom.h"
#include "da_local_exposure.h"
#include "da_night_vision.h"
#include "shared\frame_constants.h"
#include "da_output.h"

// The brightest a toned colour gets before the film curve, which makes 0.804 of it: the tone curve reaches 1 at its white
// point, and past that an sRGB picture is white and an HDR one has its highlights.
#define DA_TONED_CEILING	1.0f

// x = 1/gamma, y = brightness/2, z = contrast/2, w = 1 when no hardware ramp applies them (windowed, borderless).
static const float4 da_gamma = da_frame.da_gamma;

// 128x128, two independent tiles of blue noise (gtao_noise.h).
Texture2D<float2> s_blue_noise;

// The scene as the final pass reads it: an upscaler's reconstruction overshoots the range both ways.
float3 da_display_scene(float3 c) { return clamp(c, 0.0f, DA_SCENE_PEAK); }

// The scene's light toned and graded, before the film curve.
float3 da_display_toned(float3 scene) { return min(da_scene_to_display(scene), DA_TONED_CEILING); }

// What an HDR output shows of a toned colour past the film curve's end. The night vision's screen has its own white.
float3 da_display_beyond(float3 toned) { return max(toned - DA_TONED_CEILING, 0.0f) * (1.0f - da_nv0.x); }

// The curves alone, for what is laid over the finished pixel (da_visor.h).
float3 da_display_tone(float3 scene)
{
	const float3 toned = da_scene_to_display(scene);
	const float3 c = min(toned, DA_TONED_CEILING);
	return da_display_highlights(ACESFilm(da_nv0.x > 0.0f ? lerp(c, da_nv_phosphor(c), da_nv0.x) : c), da_display_beyond(toned));
}

// uv: where the scene was read, screen_uv: the pixel. glow is a light of the toned picture and comes back as the share
// of it the eye sees past the night vision's tube.
float3 da_display(float3 scene, inout float3 glow, float2 uv, float2 screen_uv)
{
	const float3 toned = da_scene_to_display(scene);
	float3 c = min(toned, DA_TONED_CEILING);
	const float exposure = da_local_exposure(c, uv);
	c *= exposure;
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
	return da_display_highlights(c, da_display_beyond(toned) * exposure);
}

// The curve CGammaControl::GenLUT builds for the hardware ramp; at 1/1/1 the identity.
float3 da_display_gamma(float3 c)
{
	[branch] if (da_gamma.w < 0.5f)
		return c;
	const float brightness = da_gamma.y, contrast = da_gamma.z;
	return (contrast + 0.5f) * pow(max(c, 0.0f), da_gamma.x) + (brightness - 0.5f) * 0.5f - contrast * 0.5f + 0.25f;
}

// For the 8-bit target of an sRGB output; an HDR one is dithered in the display's codes (da_output.ps).
float3 da_display_dither(float3 c, float2 pixel)
{
	const float2 n = s_blue_noise.Load(int3(uint2(pixel) & 127u, 0));
	return da_output_dither(c, n, (1.0f - da_output.x) * (1.0f / 255.0f));
}

#endif // DA_DISPLAY_H
