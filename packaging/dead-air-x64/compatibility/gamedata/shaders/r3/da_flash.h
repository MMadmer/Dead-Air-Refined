#pragma hlsl 2021
#ifndef DA_FLASH_H
#define DA_FLASH_H

#include "shared\frame_constants.h"

// The flash of a lightning discharge beside the light of the weather (Blender_Recorder_StandartBinding.cpp).
//
// fog_color, L_sun_color, L_sun_dir_w and L_sun_dir_e are the frame's one light: while a flash lasts, the discharge is
// in them. Here both stand by themselves, for whatever must not flash as a whole: the clouds, whose lightning is a
// line in the deck, the sky about it, and all that follows the sun over the ground.

static const float4 da_sun_dir = da_frame.da_sun_dir;		// the way the sun's light goes
static const float4 da_sun_color = da_frame.da_sun_color;
static const float4 da_fog_color = da_frame.da_fog_color;

static const float4 da_flash_dir = da_frame.da_flash_dir;	// from the eye to the discharge, w = 1 while it lasts
static const float4 da_flash_color = da_frame.da_flash_color;	// its light at this instant
static const float4 da_flash_sky = da_frame.da_flash_sky;	// its share of the sky's colour (thunderbolt.ltx, sky_color)

// What a discharge adds to the sky's colour in a direction: a glow of sixteen degrees about it, and a sixth of its
// authored share everywhere else.
float3 da_flash_glow(float3 dir)
{
	[branch] if (da_flash_dir.w < 0.5f)
		return 0.0f;
	const float chord2 = saturate(2.0f - 2.0f * dot(dir, da_flash_dir.xyz));
	return da_flash_sky.rgb * (0.15f + 3.5f * exp(-chord2 * (1.0f / (2.0f * 0.28f * 0.28f))));
}

#endif
