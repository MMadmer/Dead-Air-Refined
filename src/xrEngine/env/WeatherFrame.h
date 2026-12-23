// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The weather as one frame has it: what the sky, the air and the light are, a flash of lightning in it, and that flash by
// itself for whoever lights its own surroundings with it.
#pragma once

#include "xrCore/_vector3d.h"
#include "xrCore/_vector4.h"

namespace env
{
// The numbers of EnvironmentFrame::weather. A flash is in the colours of the sky, the fog and the sun, and the sun stands
// where the bolt is while it lasts.
struct WeatherFrame
{
    // The clock the weather runs by, seconds of the day: the level's own, moved so that the cycles' dawn and dusk are the
    // season's.
    float clock{43200.f};
    // How far the sky is between its two pictures: 0 the first, 1 the second.
    float weight{};

    float far_plane{400.f};

    Fvector3 sky_color{1.f, 1.f, 1.f};
    float sky_rotation{};
    Fvector4 clouds_color{1.f, 1.f, 1.f, 1.f}; // w: how opaque they are
    float clouds_rotation{};

    Fvector3 fog_color{1.f, 1.f, 1.f};
    float fog_density{};
    float fog_distance{400.f};
    float fog_near{340.f};
    float fog_far{396.f};

    Fvector3 ambient{};
    Fvector4 hemi_color{1.f, 1.f, 1.f, 1.f}; // w: the renderer's correction
    Fvector4 env_color{}; // of the reflections; w: the weight
    Fvector3 sun_color{1.f, 1.f, 1.f};
    Fvector3 sun_dir{0.f, -1.f, 0.f}; // the way the light goes
    float sun_shafts{};
    float sun_reflection{};

    float rain_density{}; // how much falls, 0..1, whatever it is
    Fvector3 rain_color{};
    float wetness{}; // of what is out in it: what falls as water
    float snow{}; // what falls as snow, or what the weather is written with
    float season{}; // the factor the scripts set (CEnvironment::SetSeason)

    float water_intensity{1.f};
    // What the weather is written with, for the shaders of the mods; the wind that blows is EnvironmentFrame::wind.
    float wind_velocity{};
};

// The discharge of EnvironmentFrame::lightning.
struct LightningFrame
{
    bool active{};
    bool hidden{}; // it stays in the cloud: a glow without a channel to look at
    Fvector3 direction{0.f, 1.f, 0.f}; // from the eye to it
    Fvector3 color{}; // of this instant, black without one

    // What the flash has put into the weather's colours, for whoever takes that out again and lights the place the bolt is
    // at instead.
    Fvector3 sky_add{};
    Fvector3 fog_add{};
    Fvector3 sun_add{};
    Fvector3 sun_dir{0.f, -1.f, 0.f}; // the sun's own direction

    // The channel in the cloud: a bent line, by its heading, its length in metres and its bend as a share of the length.
    float channel_heading{};
    float channel_length{3000.f};
    float channel_bend{};
};
} // namespace env
