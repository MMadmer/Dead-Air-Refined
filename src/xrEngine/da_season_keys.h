// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// xrEngine internal: the season keys of dead_air_x64_seasons.ltx that both the snow (da_snow_field.cpp) and the
// climate (da_climate.cpp) read - the snow targets and looks, the precipitation phase, the temperature and the
// built-in ice keys. Loaded once, on first use.

#include "da_snow_field.h"

#include <array>

enum EPhase : int
{
    phase_snow = 0,
    phase_sleet,
    phase_rain
};
inline constexpr pcstr phase_name[3] = {"snow", "sleet", "rain"};

// What falls and the air it falls through (configs\engine\climate.ltx), for the climate's weather and for any other.
struct SDaFall
{
    float rain_full, snow_full, sleet_liquid, fresh_density, glaze_air, snow_air, rain_air, warmest_hour;
    Fvector2 sleet_air;
    float swing_flattens, phase_holds, phase_eases, blowing_haze;

    void Read(const Tuning::Section& in)
    {
        in(rain_full, "rain_full", EPS);
        in(snow_full, "snow_full", EPS);
        in(sleet_liquid, "sleet_liquid", 0.f, 1.f);
        in(fresh_density, "fresh_density", 1.f);
        in(glaze_air, "glaze_air");
        in(snow_air, "snow_air");
        in(rain_air, "rain_air");
        in(sleet_air, "sleet_air");
        in(warmest_hour, "warmest_hour");
        in(swing_flattens, "swing_flattens");
        in(phase_holds, "phase_holds", 0.25f);
        in(phase_eases, "phase_eases", EPS);
        in(blowing_haze, "blowing_haze");
    }
};
inline const Tuning::Table<SDaFall> g_da_fall{"engine_climate_precipitation"};

// How many times in a day of the game it is drawn what falls.
inline double da_fall_draws() { return 24.0 / double(g_da_fall->phase_holds); }

// The liquid share of what falls.
inline float da_fall_liquid(int phase)
{
    return phase == phase_rain ? 1.f : phase == phase_sleet ? g_da_fall->sleet_liquid : 0.f;
}

// What falls keeps the air consistent with it while it falls: no snow at +8 C, no rain at -6 C.
inline float da_fall_air(float t, int phase, bool glaze)
{
    if (glaze)
        return std::min(t, g_da_fall->glaze_air);
    if (phase == phase_snow)
        return std::min(t, g_da_fall->snow_air);
    if (phase == phase_rain)
        return std::max(t, g_da_fall->rain_air);
    return clampr(t, g_da_fall->sleet_air.x, g_da_fall->sleet_air.y);
}

// A curve of twelve values, each on the 15th of its month.
inline void da_read_months(const Tuning::Section& in, pcstr line, DaSeasonCurve& curve)
{
    std::array<float, 12> values{};
    in(values, line);
    curve.clear();
    for (size_t month = 0; month < values.size(); ++month)
        curve.add(da_season_key_day[month], values[month]);
}

struct SColourCurve
{
    DaSeasonCurve ch[3];

    Fvector at(float day) const
    {
        Fvector c;
        c.set(std::max(ch[0].at(day), 0.f), std::max(ch[1].at(day), 0.f), std::max(ch[2].at(day), 0.f));
        return c;
    }
};

struct SSnowKeys
{
    SSnowTargets targets;
    DaSeasonCurve state[4]; // fresh, settled, old, wet
    DaSeasonCurve age, crust, wet, drift, comp_road, rho_open, rho_road, dirt_road, litter_trees;
    SColourCurve albedo[3]; // open, road, trees

    DaSeasonCurve p_snow, p_mixed, p_rain, snowfall_share, p_precip, thunder, glaze, frost_night;
    DaSeasonCurve t_mean, t_sigma, t_range;
    bool t_mean_keys = true; // false: the annual cosine fit below stands in for the monthly means
    float t_a = 0.f, t_b = 0.f, t_phase = 0.f;
    float ts = 0.f, tl = 0.f, tw = 1.f;
    // Precipitation days run this much colder, with this factor on the day-to-day spread.
    float t_precip_bias = 0.f, t_precip_sigma = 1.f;
    // Decision D6: everything falls as snow from snow_from to snow_to (days, wrapping the new year).
    float snow_from = 0.f, snow_to = 0.f;

    // Never shorter than the zero-grass window (28 Feb runs to its midnight there, to noon in the data).
    bool snow_only(float day) const
    {
        const float d = da_season_wrap(day);
        if (da_snow_winter_window(d))
            return true;
        return snow_from <= snow_to ? (d >= snow_from && d <= snow_to) : (d >= snow_from || d <= snow_to);
    }
    float mean_temperature(float day) const
    {
        return t_mean_keys ? t_mean.at(day) : t_a + t_b * std::cos(PI_MUL_2 * (day - t_phase) / 365.f);
    }

    DaSeasonCurve ice_still, ice_flowing, ice_snow_cover, ice_snow_depth;
};

// The keys, loaded on first use: dead_air_x64_seasons.ltx, and configs\engine\seasons.ltx for a line it does not have.
const SSnowKeys& da_snow_keys();
