// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sky of the moment (docs/dead-air/WEATHER.md, "The sky"): the two pictures the weather is between, turned to the sun
// and lit for its height by a model of the air (r3\da_sky_relight.h), as one cube with its mips. What reads the sky by its
// names - the haze, the reflections, the water, the rays - gets that cube for both of the two; the dome makes the same of
// the pictures themselves.
#pragma once

#include "SH_Texture.h"
#include "xrEngine/env/WeatherFrame.h"

namespace xray::render
{
class CBackend;

// The model's table and what the pictures say of their sun: what da_sky_relight.h reads.
inline constexpr pcstr da_sky_model_rt = "$user$sky_model";
inline constexpr pcstr da_sky_fit_rt = "$user$sky_fit";

// The passes are compiled as a level loads.
void da_sky_level_load();
// The pictures of the frame, before it is drawn, and their small copies; `anew`: they are not those of the frame before.
// The small sky is the reflections', which a screen of the interface may be without.
void da_sky_show(const ref_texture (&pictures)[2], const ref_texture (&copies)[2], bool anew, bool reflected);
// No sky is up.
void da_sky_clear();
// CRender::Render, immediate context, before anything that reads the sky.
void da_sky_run(CBackend& cmd);
void da_sky_destroy();

// The constants of da_sky_relight.h.
Fvector4 da_sky_sun(const env::WeatherFrame& weather);
Fvector4 da_sky_drawn(const env::WeatherFrame& weather);
} // namespace xray::render
