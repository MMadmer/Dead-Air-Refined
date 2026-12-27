#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The narrow glint of a wet ground. A film of water fills the grain of asphalt and stone: over the broad highlight of
// the material itself the sun, the moon and the lamps draw a second, thin one, which the grazing view stretches
// towards the eye and the relief of the surface breaks up. Folded into the light model every light pass shares
// (lmodel.h, da_spec_ggx), so a dry pixel costs one comparison.
#ifndef DA_WET_GLINT_H
#define DA_WET_GLINT_H

#include "da_first_person.h"
#include "da_wetness.h"

// da_wet_film (cl_da_wet_film): x the most of the film on the ground of the level, 0 while there is none or the preset
// leaves the glint out; yzw the world's up in view space.
static const float4 da_wet_film = da_frame.da_wet_film;

// The film on the pixel a light pass is shading (da_wet_film_pixel, called by da_pbr_pixel).
static float da_px_film = 0.0f;

// Only where the sky reaches, on what lies rather than stands - water leaves a wall -, off the litter under the grass and
// off the first-person hands.
void da_wet_film_pixel(gbuffer_data gbd)
{
	[branch] if (da_wet_film.x > 0.0f && !da_first_person(int2(gbd.pixel), gbd.P.z))
		da_px_film = da_wet_at_view(gbd.P).x * saturate((gbd.hemi - 0.30f) * 2.2f) * saturate((dot(gbd.N, da_wet_film.yzw) - 0.5f) * 2.5f)
			* da_film_holds(gbd.gloss);
}

// GGX over water's reflectance of 2 %, alpha^2 0.008 with the pixel's own spread (spread: da_spec_aa_a2). The answer is a
// share of the light's specular strength, which is several times its colour (u_diffuse2s), so the peak is held at about
// the colour itself: the scene keeps far more light than a display shows, and what is brighter comes white through the
// haze and the antialiasing. The curve bends late, or the grazing view and the spread of a far slope reach the peak all
// over it: a wet road glistens, it does not flare.
float da_wet_glint(float spread, float nh, float nv, float nl, float lh)
{
	[branch] if (da_px_film <= 0.0f)
		return 0.0f;
	const float a2 = 0.008f + min(spread, 0.1f);
	const float d = nh * nh * (a2 - 1.0f) + 1.0f;
	const float vis = 1.0f / (4.0f * (nv * (1.0f - a2) + a2) * (nl * (1.0f - a2) + a2));
	const float fc = 1.0f - lh;
	const float fc2 = fc * fc;
	const float x = a2 / (d * d) * vis * (0.02f + 0.98f * fc2 * fc2 * fc) * nl;
	return da_px_film * 0.12f * x / (8.0f + x);
}

#endif // DA_WET_GLINT_H
