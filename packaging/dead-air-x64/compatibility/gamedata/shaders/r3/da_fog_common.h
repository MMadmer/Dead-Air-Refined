#pragma hlsl 2021
#ifndef DA_FOG_COMMON_H_INCLUDED
#define DA_FOG_COMMON_H_INCLUDED

// One haze for every pass.
//
// The deferred combine and the forward passes each used to fog themselves, which is fine only
// while the numbers agree. They did not. The scene dissolves through three terms - the linear
// weather ramp, a height layer, and a colour taken from the sky along the view ray, all capped
// by a density ceiling - while water and smoke had the linear ramp alone, over a longer
// distance at that. In thick weather that left a lake sitting bright and sharp inside murk
// that had already swallowed the shore around it.
//
// So the haze is made once a frame, as a volume over the view (da_haze.cs), and every pass takes
// it from there with one fetch, da_haze_at below.
//
// The maths of the volume lives here too, for the shaders of mods that fog themselves: such a
// pass brings the distance ramp, from fog_params or the fog plane (both of the same bounds,
// Blender_Recorder_StandartBinding.cpp, fog_bounds), and its own sample of the sky.

#include "da_flash.h"

// The volume of the frame's haze (da_haze.cpp): across the screen, down it, and by the square root of the distance to
// where the fog of the weather is full, past which nothing changes. Its outer cells lie on the bounds of all three.
#define DA_HAZE_SIZE	float3(48.0f, 32.0f, 32.0f)
Texture3D s_da_haze;
sampler smp_da_haze;

// The haze between the eye and a point seen at uv of the screen, this many metres away. rgb: the light it sends to the
// eye, linear and at the frame's exposure as the scene's targets keep it; a: how much of what lies behind it hides.
float4 da_haze_at(float2 uv, float dist)
{
	const float3 at = float3(uv, sqrt(saturate(dist / da_frame.fog_params.z)));
	return s_da_haze.SampleLevel(smp_da_haze, (at * (DA_HAZE_SIZE - 1.0f) + 0.5f) / DA_HAZE_SIZE, 0);
}

// The same for the pixel being drawn, from its SV_Position; w is its view depth.
float4 da_haze_at_pixel(float4 pixel)
{
	const float2 ray = pixel.xy * da_frame.pos_decompression_params.zw - da_frame.pos_decompression_params.xy;
	return da_haze_at(pixel.xy * da_frame.pos_decompression_params2.zw, pixel.w * length(float3(ray, 1.0f)));
}

// The scene's light behind the haze.
float3 da_haze_over(float3 light, float4 haze) { return light * (1.0f - haze.a) + haze.rgb; }

static const float4 da_fog = da_frame.da_fog;      // x sky share, y sky mip, z height density, w height falloff
static const float4 da_fog2 = da_frame.da_fog2;     // x density ceiling, y layer base altitude, z horizon flattening
static const float4 da_sky_tint = da_frame.da_sky_tint; // rgb the weather's own sky colour

// The rain, as the weather constant the engine already solves it into (binder_da_rain2):
// x = rain rate R in mm/h, y = extinction sigma_ext = 0.312*R^0.67 per KILOMETRE,
// z = the rain quality tier, w reserved. Declared here rather than per-shader because rain
// extinction belongs to the haze: it is what makes a downpour close the distance in.
static const float4 da_rain2 = da_frame.da_rain2;

// Rain is extinction like any other. Falling water is a suspension of drops with a real
// scattering cross-section, so a 25 mm/h storm removes ~2.7 per km - a third of the far end of
// a 150 m view. This is where the fix for the crown-tears-against-the-sky band lives too: the
// horizon stops being a hard plane once the murk in front of it grows with the weather.
//
// Added as a SECOND independent opacity over the linear ramp, exactly the way the height layer
// is, so fog_near/fog_far keep meaning what they say and dry weather is bit-identical.
float da_fog_rain_depth(float linear_fog, float depth)
{
	const float rainf = 1.0h - exp(-depth);
	return saturate(linear_fog + rainf * (1.0h - linear_fog));
}

float da_fog_rain(float linear_fog, float dist)
{
	[branch] if (da_rain2.y <= 0.001h)
		return linear_fog;

	// The published sigma is per kilometre; the path is in metres.
	return da_fog_rain_depth(linear_fog, da_rain2.y * 0.001h * max(dist, 0.0h));
}

// Height fog, added to a linear factor as a SECOND independent opacity rather than replacing
// it - fog_near/fog_far keep working. Density falls off exponentially with altitude and the
// integral along the view ray is taken analytically; a near-horizontal ray is the degenerate
// case, where the division by the vertical component is unstable, so its limit is a branch.
float da_fog_layer(float linear_fog, float3 wp, float3 cam, float dist)
{
	[branch] if (da_fog.z <= 0.001h)
		return linear_fog;

	const float b = max(da_fog.w, 0.0001h);
	const float ry = (wp.y - cam.y) / max(dist, 0.001h);
	// Height counts from the LAYER's reference altitude, not from world zero: the player
	// usually stands near zero and the factor came out ~1 for any falloff.
	const float base = exp(-clamp(cam.y - da_fog2.y, -500.0h, 500.0h) * b);
	const float integ = (abs(ry) > 0.0001h)
		? base * (1.0h - exp(-dist * ry * b)) / (ry * b)
		: base * dist;
	// Density is per METRE of path: the 0..4 knob means thousandths, and the scale is applied
	// here rather than in the binder so the raw value survives the branch threshold above.
	// The integral is optical depth; opacity is 1-exp(-tau).
	const float fogH = 1.0h - exp(-da_fog.z * 0.001h * max(integ, 0.0h));
	return saturate(linear_fog + fogH * (1.0h - linear_fog));
}

// Both of them. The rain is folded in here and not at each call site, so that the passes which fog themselves cannot
// end up disagreeing about how far you can see in a storm.
float da_fog_height(float linear_fog, float3 wp, float3 cam, float dist)
{
	return da_fog_layer(da_fog_rain(linear_fog, dist), wp, cam, dist);
}

// Density ceiling: a little contrast at the horizon keeps the hill silhouettes.
float da_fog_ceiling(float fog)
{
	[branch] if (da_fog2.x > 0.001h && da_fog2.x < 0.999h)
		return min(fog, da_fog2.x);
	return fog;
}

// Direction to sample the sky in. Flattened toward the horizon because scattering happens
// along the ray TO the object, and that ray is nearly horizontal. Without this a tall tree was
// painted with the sky ABOVE ITSELF and came out brighter than the murk around it at sunset.
float3 da_fog_sky_dir(float3 wp, float3 cam)
{
	float3 vd = normalize(wp - cam);
	vd.y *= saturate(1.0h - da_fog2.z);
	return normalize(vd);
}

// The colour the haze converges to. sky_sample is lerp(cube0, cube1, weight) taken by the
// caller at mip da_fog.y - blurred on purpose, since fog wants the general tone of a direction
// and not the cloud pattern.
//
// The SKYDOME tint and brightness, not env_color: the cubes are the very skybox textures, but
// the dome on screen is tinted by the weather's sky_color and scaled 2*0.33 (sky2.vs/ps),
// while env_color is the IBL tint - a different value. Fogged silhouettes converged to a
// colour the visible sky NEVER had: the bright-ghosts-in-front-of-dark-sky bug.
float3 da_fog_mix_sky(float3 base_rgb, float3 sky_sample)
{
	const float3 sky = da_sky_tint.rgb * sky_sample * 0.66h;
	return lerp(base_rgb, sky, saturate(da_fog.x));
}

// The dome's colour in a direction, the glow of a lightning flash in it: what a sample of the sky's cubes is
// multiplied by. The overcast that darkens the sky darkens the glow behind it.
float3 da_sky_color(float3 dir)
{
	return da_sky_tint.rgb + da_flash_glow(dir) * (1.0f - da_sky_tint.w);
}

// The same mix for a sample taken in a direction.
float3 da_fog_mix_sky(float3 base_rgb, float3 sky_sample, float3 dir)
{
	return lerp(base_rgb, da_sky_color(dir) * sky_sample * 0.66h, saturate(da_fog.x));
}

// True when any extra term is worth the branch. Every caller gates on this, which is why the
// rain has to be in it: without the third test a level with no height layer and no sky share
// would skip da_fog_height entirely and the storm would take nothing off the distance.
bool da_fog_extras_on()
{
	return da_fog.x > 0.001h || da_fog.z > 0.001h || da_rain2.y > 0.001h;
}

#endif
