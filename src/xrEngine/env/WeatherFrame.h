// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The weather as one frame has it: what the sky, the air and the light are, and by itself the flash of lightning in it.
#pragma once

#include "xrCore/_vector2.h"
#include "xrCore/_vector3d.h"
#include "xrCore/_vector4.h"

#include <array>
#include <optional>

namespace env
{
// The sun the sky's pictures are turned to and lit by (r3\da_sky_relight.h).
struct SkySun
{
    Fvector2 side{0.f, 1.f}; // where it stands about the eye, x and z of the world, one long
    float height{}; // radians over the horizon, below zero under it, where sun_dir is held above it
    // The heights of the sun the two pictures were painted for, radians; none for a picture that is no hour's of a day.
    std::array<std::optional<float>, 2> painted;
};

// What a timeline of the weather (Timeline.h) brings from a side: at the eye, and ahead and behind along its way.
struct FrontFrame
{
    // How far from the eye the outer places of `clouds` are, metres.
    static float Reach();

    Fvector2 way{0.f, -1.f}; // it goes this way over the ground, x and z of the world
    float wind_ms{}; // at 10 m
    float strikes{}; // of its lightning, a minute
    // How far the deck is closed, 0..1, at -Reach, a third of that, the same ahead and +Reach along the way.
    std::array<float, 4> clouds{};
    // The rain it brings, 0..1, at even places from -Reach to +Reach along the way: the middle one is the eye.
    static constexpr u32 rain_places = 17;
    std::array<float, rain_places> rain{};
};

// The numbers of EnvironmentFrame::weather, without the flash of a discharge.
struct WeatherFrame
{
    // The clock the weather runs by, seconds of the day: the level's own, moved so that the cycles' dawn and dusk are the
    // season's.
    float clock{};
    // How far the sky is between its two pictures: 0 the first, 1 the second.
    float weight{};
    SkySun sky_sun;

    float far_plane{};

    Fvector3 sky_color{1.f, 1.f, 1.f};
    float sky_rotation{};
    Fvector4 clouds_color{1.f, 1.f, 1.f, 1.f}; // w: how opaque they are
    float clouds_rotation{};

    Fvector3 fog_color{1.f, 1.f, 1.f};
    float fog_density{};
    float fog_distance{};
    float fog_near{};
    float fog_far{};

    Fvector3 ambient{};
    Fvector4 hemi_color{1.f, 1.f, 1.f, 1.f}; // w: the renderer's correction
    Fvector4 env_color{}; // of the reflections; w: the weight
    Fvector3 sun_color{1.f, 1.f, 1.f};
    Fvector3 sun_dir{0.f, -1.f, 0.f}; // the way the light goes
    float sun_shafts{};
    float sun_reflection{};

    float rain_density{}; // how much falls at the eye, 0..1, whatever it is (RainFrame)
    float asked_rain{}; // the weather's own, the mean of the country with a storm's over the eye: the sky's and the clouds'
    Fvector3 rain_color{};
    float wetness{}; // of what is out in it at the eye: what falls as water
    float snow{}; // what falls as snow at the eye, or what the weather is written with
    float season{}; // the factor the scripts set (CEnvironment::SetSeason)

    float water_intensity{1.f};
    FrontFrame front;
    // What the weather is written with, for the shaders of the mods; the wind that blows is EnvironmentFrame::wind.
    float wind_velocity{};
};
// What stands before the first weather is mixed.
WeatherFrame NoWeather();

// The discharge of EnvironmentFrame::lightning (Lightning.h): a light of its own beside the sun.
struct LightningFrame
{
    bool storm{}; // discharges come and go now
    bool active{};
    bool hidden{}; // it stays in the cloud: its light comes from the whole sky about it
    u32 number{}; // one more with every discharge
    Fvector3 direction{0.f, 1.f, 0.f}; // from the eye to it
    Fvector3 color{}; // of this instant, black without one

    // Its shares of the weather's colours, by the weather's own numbers.
    Fvector3 sky{};
    Fvector3 fog{};
    Fvector3 sun{};

    // The bent line of the channel in the cloud: its start, its bend and its end.
    std::array<Fvector3, 3> deck{};
};
} // namespace env
