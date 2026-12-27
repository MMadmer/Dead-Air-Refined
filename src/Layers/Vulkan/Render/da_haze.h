// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The haze of the frame (docs/dead-air/WEATHER.md, "The haze"): the light the air sends to the eye and how much it hides,
// by the direction and the distance, as a volume over the view that every pass fogs itself from (da_haze_at of
// r3\da_fog_common.h).
#pragma once

#include "xrEngine/env/WeatherFrame.h"

#include <array>

namespace xray::render
{
class CBackend;

// The volume, as s_da_haze has it in any pass that reads it (CBlender_Compile::SetMapping).
inline constexpr pcstr da_haze_rt = "$user$da_haze";
// The showers over the sky, across the screen and down it as the volume has it (s_da_curtain of da_clouds.ps).
inline constexpr pcstr da_curtain_rt = "$user$da_curtain";
// Its cells across the screen, down it and away from the eye: DA_HAZE_SIZE of da_fog_common.h.
inline constexpr std::array<u32, 3> da_haze_size{48, 32, 32};

// The pass is compiled and the volume made as a level loads.
void da_haze_level_load();
// CRender::Render, immediate context, behind the sky of the moment and ahead of every view.
void da_haze_run(CBackend& cmd);
void da_haze_destroy();

// da_haze_sun of da_haze.cs: the light of the sun on the air, `reaches` of it past the clouds, and how far the thin haze
// goes by it. A picture that is no hour's of a day tells nothing of the sun (a night's, a weather effect's, any while the
// sun does not move), and under the ground there is none: the haze keeps the colour of its full depth there.
[[nodiscard]] inline Fvector4 da_haze_sun(const env::WeatherFrame& weather, float reaches, bool open)
{
    const auto& painted = weather.sky_sun.painted;
    const float told = (painted[0] ? 1.f - weather.weight : 0.f) + (painted[1] ? weather.weight : 0.f);
    const Fvector3& sun = weather.sun_color;
    return {sun.x * reaches, sun.y * reaches, sun.z * reaches, open ? told : 0.f};
}
} // namespace xray::render
