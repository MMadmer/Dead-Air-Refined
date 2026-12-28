#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the display is given (Backend/DisplayOutput.h). The finished picture and the interface are a display's codes: a
// gamma of 2.2 whose 1 is the paper white. In sRGB they end there; with an HDR output the highlights go on above 1, up to
// the brightest the display shows. docs/dead-air/OUTPUT_TRANSFORM.md, section 4.
#ifndef DA_OUTPUT_H
#define DA_OUTPUT_H

#include "shared\frame_constants.h"

// Bound in r2.cpp: x = 1 with an HDR output, y = the paper white and z = the brightest light in nits, w = 1 for scRGB.
static const float4 da_output = da_frame.da_output;

#define DA_DISPLAY_GAMMA 2.2f

// The light, in shares of the paper white, one step of the toned colour is worth where the film curve is left: the slope
// of ACESFilm(t) ^ 2.2 at t = 1 (the same number in DisplayOutput.cpp).
#define DA_DISPLAY_JOIN 0.3585f

// The rows of the matrix a player sees the light through (r4_rendertarget_phase_output.cpp); one of none by default.
uniform float4 da_sight_r;
uniform float4 da_sight_g;
uniform float4 da_sight_b;
float3 da_sight(float3 light) { return max(float3(dot(light, da_sight_r.rgb), dot(light, da_sight_g.rgb), dot(light, da_sight_b.rgb)), 0.0f); }

float3 da_display_light(float3 code) { return pow(max(code, 0.0f), DA_DISPLAY_GAMMA); }
float3 da_display_code(float3 light) { return pow(max(light, 0.0f), 1.0f / DA_DISPLAY_GAMMA); }

// The picture with the highlights an HDR display shows. `beyond` is what the toned colour has over 1, where the film
// curve ends: it goes on from there at the curve's own slope and bends to the display's brightest.
float3 da_display_highlights(float3 code, float3 beyond)
{
	[branch] if (da_output.x < 0.5f)
		return code;
	const float3 light = da_display_light(code);
	const float3 room = max(da_output.z / da_output.y - light, 1e-3f);
	return da_display_code(light + room * (1.0f - exp(-DA_DISPLAY_JOIN * beyond / room)));
}

// Two uniform numbers summed are triangular noise of one step each way: the rounding error of the target is then the
// same whatever the colour, and a smooth gradient has no steps. n is a texel of blue noise, which keeps the grain in the
// finest detail.
float3 da_output_dither(float3 c, float2 n, float step_size) { return c + (n.x + n.y - 1.0f) * step_size; }

// Rec. 709 to Rec. 2020 primaries (ITU-R BT.2087).
float3 da_rec2020(float3 c)
{
	return float3(
		dot(c, float3(0.6274f, 0.3293f, 0.0433f)),
		dot(c, float3(0.0691f, 0.9195f, 0.0114f)),
		dot(c, float3(0.0164f, 0.0880f, 0.8956f)));
}

// Nits as the codes of SMPTE ST 2084.
float3 da_pq(float3 nits)
{
	const float3 y = pow(saturate(nits / 10000.0f), 0.1593017578125f);
	return pow((0.8359375f + 18.8515625f * y) / (1.0f + 18.6875f * y), 78.84375f);
}

#endif // DA_OUTPUT_H
