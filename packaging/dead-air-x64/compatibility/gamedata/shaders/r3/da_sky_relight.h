#ifndef DA_SKY_RELIGHT_H_INCLUDED
#define DA_SKY_RELIGHT_H_INCLUDED

// The two pictures of the weather's sky under the sun of the moment. A picture was painted for one place of the sun:
// where it shows that place (da_sky_fit.cs), it is turned to the side the sun stands at and lit by what the sky's model
// (da_sky_model.h) says of the sun's height now over what it says of the height it was painted for, as strongly as the
// picture itself follows the model. At the painted height it is the picture as it is; a sky that shows no sun, a
// weather effect's and a night's stay as they are at any hour.

#include "da_sky_model.h"
#include "shared\frame_constants.h"

Texture3D s_sky_model;
Texture2D s_sky_fit; // a texel a picture: xy the side of the sun in it (x, z), z how it follows the model, w 1 for one that does

static const float4 da_sky_sun = da_frame.da_sky_sun; // xy the side the sun stands at (x, z), z its height's layer of the model, w the second picture's share
static const float4 da_sky_drawn = da_frame.da_sky_drawn; // xy the layers of the heights the pictures were painted for, below zero for none; zw cosine and sine of the sky's rotation

// The look into picture `i` for a direction of the world, and what its colour there is multiplied by.
float3 da_sky_picture(uint i, float3 dir, out float3 light)
{
	const float4 fit = s_sky_fit.Load(int3(i, 0, 0));
	light = 1.0f;
	float2 turn = da_sky_drawn.zw;
	[branch] if (fit.w > 0.0f)
	{
		turn = float2(dot(da_sky_sun.xy, fit.xy), da_sky_sun.x * fit.y - da_sky_sun.y * fit.x);
		const float3 now = s_sky_model.SampleLevel(smp_rtlinear, da_sky_model_at(dir, da_sky_sun.xy, da_sky_sun.z), 0).rgb;
		const float3 painted = s_sky_model.SampleLevel(smp_rtlinear, da_sky_model_at(dir, da_sky_sun.xy, da_sky_drawn[i]), 0).rgb;
		light = clamp(pow(now / painted, fit.z), 0.5f, 2.0f);
	}
	return float3(turn.x * dir.x - turn.y * dir.z, dir.y, turn.y * dir.x + turn.x * dir.z);
}

#endif
