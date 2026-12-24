#pragma hlsl 2021
#ifndef DA_LOCAL_EXPOSURE_H
#define DA_LOCAL_EXPOSURE_H


#include "da_light_units.h"
// The local exposure: a dark room and the bright doorway of the same frame each at a gentler exposure of its own. The
// maps are a 90-line picture of the frame's log2 luminance and its square, blurred (r4_rendertarget_phase_da_local_exposure.cpp);
// from the two a pixel takes its surroundings' brightness the way a guided filter does: where the surroundings are one
// brightness it is their mean, so the detail inside keeps its contrast, and across a strong edge it is the pixel's own,
// so no light spills over the edge as a halo.

Texture2D s_da_lexp;
Texture2D s_da_lexp_mean;

// The logarithm is stored round zero: the variance is a difference of two nearly equal halves.
#define DA_LEXP_BIAS 4.0f

// Of a toned colour, up to its white: the exposures are the same on every display.
float da_lexp_log(float3 c) { return log2(max(dot(min(c, 1.0f), DA_LUMINANCE), 1.0f / 512.0f)) + DA_LEXP_BIAS; }

// The maps' passes: xy - one texel of the map in uv (the blur: along its axis), z - this frame's share of the mean.
uniform float4 da_lexp_step;
// The consumer (combine_2): x - strength, 0 off.
uniform float4 da_lexp;

// What the toned colour c is multiplied by.
float da_local_exposure(float3 c, float2 uv)
{
	[branch] if (da_lexp.x < 0.01f)
		return 1.0f;
	const float2 m = s_da_lexp.SampleLevel(smp_rtlinear, uv, 0).xy;
	const float frame = s_da_lexp_mean.SampleLevel(smp_rtlinear, float2(0.5f, 0.5f), 0).x;
	const float spread = max(m.y - m.x * m.x, 0.0f);
	const float around = lerp(m.x, da_lexp_log(c), spread / (spread + 0.6f));

	// Stops under the frame's mean. A stop or less is the scene's own light and shade and stays as it is.
	const float under = frame - around;
	const float beyond = under * abs(under) / (abs(under) + 0.75f);
	// A dark frame is night or a cellar and is meant to be: only a lit one is evened, and what is black is never lifted.
	const float lit = saturate((frame + 1.0f) * 0.4f);
	const float lift = min(max(beyond, 0.0f) * 0.26f, 0.75f) * saturate((around + 4.0f) * 0.5f);
	const float hold = min(max(-beyond, 0.0f) * 0.13f, 0.45f);
	return exp2((lift - hold) * lit * da_lexp.x);
}

#endif
