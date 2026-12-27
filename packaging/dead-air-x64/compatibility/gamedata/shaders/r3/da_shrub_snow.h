#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The colour of the snow on the shrubs and the trees (docs/dead-air/SHRUBS.md "Snow on the plants"). The ground's snow is
// lit and white-balanced by its material code (da_snow_light.h, combine_1.ps); a plant keeps its own code - the snow layer
// takes the snow's for its grid - and under a warm sun and a warm sky its snow read beige beside the ground's. So what the
// snow's code does to the light is done to the albedo here, by the same functions: the frame's light on a level place of
// the ground's snow over the same light on a plant. Vertex shaders alone, one colour for the whole frame, so that a leaf,
// a far part and a billboard wear the same snow.
#ifndef DA_SHRUB_SNOW_H
#define DA_SHRUB_SNOW_H

#include "da_light_units.h"
#include "da_snow_light.h"

// What the billboards' bake paints the snow with (G-buffer encoding, a neutral grey): da_tree_lod.ps puts the frame's snow
// in its place by its share of the texel, so no change of the light bakes anything again.
#define SHRUB_SNOW_BAKED	0.75f
// Smooth snow's gloss (da_snow_layer.ps DA_SN_GLOSS).
#define SHRUB_SNOW_GLOSS	0.012f
// The share of a crown's snow the sun reaches; the rest lies in the crown's own shadow.
#define SHRUB_SNOW_SUNLIT	0.5f

// The snow's share of the pixel's albedo, told to the bake's pixel shaders alone (da_tree_bake_*.ps).
#ifndef SHRUB_SNOWED
#define SHRUB_SNOWED(share)
#endif

uniform float4	da_snow_albedo_open;	// the open snow's albedo of the month (linear rgb)
TextureCube		env_s0;
TextureCube		env_s1;

// The albedo of the snow on a plant (G-buffer encoding: what combine_1.ps multiplies the light by). A colour past one is
// taken down whole: cut by the channel, the balance would be gone where it is needed most.
float3	shrub_snow_albedo	(bool baked)
{
	[branch] if (baked)
		return float3(SHRUB_SNOW_BAKED, SHRUB_SNOW_BAKED, SHRUB_SNOW_BAKED);
	const float3 up = float3(0.0f, 1.0f, 0.0f), to_sun = -L_sun_dir_w;
	// The sky's light as hmodel.h takes it, the sun's as lmodel.h.
	const float4 tint = da_frame.da_particle_env;
	const float3 sky_e = tint.rgb * lerp(env_s0.SampleLevel(smp_rtlinear, up, 0.0f).rgb, env_s1.SampleLevel(smp_rtlinear, up, 0.0f).rgb, tint.w);
	const float3 sky = sky_e * sky_e + da_frame.da_particle_amb.rgb;
	const float3 sun = L_sun_color * (DA_LIGHT_DIFFUSE * SHRUB_SNOW_SUNLIT);
	const float nl = saturate(to_sun.y);
	const float3 ground = pow(max(da_snow_albedo_open.rgb * DA_SNOW_TINT, 0.0f), 1.0f / 2.2f);
	const float wb = da_snow_wb_weight(ground, L_sun_color);
	const float3 on_ground = sun * da_snow_light(float4(nl, nl, nl, 0.0f), up, up, to_sun, false).rgb * lerp(1.0f, da_snow_wb_gain(L_sun_color), wb)
		+ sky * lerp(1.0f, da_snow_wb_gain(sky) * DA_SNOW_SKY_TINT, wb);
	const float3 c = ground * on_ground / max(sun * nl + sky, 1e-4f);
	return c / max(max(c.r, max(c.g, c.b)), 1.0f);
}

#endif // DA_SHRUB_SNOW_H
