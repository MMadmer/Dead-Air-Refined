// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "env/SunLight.h"

#include "env/Weather.h"
#include "xrCore/Tuning.h"

namespace env
{
namespace
{
struct StockSun
{
    float latitude, longitude, day;
    void Read(const Tuning::Section& in)
    {
        in(latitude, "latitude", -89.f, 89.f);
        in(longitude, "longitude", -180.f, 180.f);
        in(day, "day");
    }
};
const Tuning::Table<StockSun> g_stock_sun{"engine_stock_sun"};

// The light goes out between two heights over the horizon and never comes from under the lower one.
struct LowSun
{
    float out, full;
    Fvector2 colour;
    void Read(const Tuning::Section& in)
    {
        float degrees{};
        in(degrees, "out", 0.f, 80.f);
        out = degrees * PI / 180.f;
        in(degrees, "full", 0.f, 90.f);
        full = std::max(degrees * PI / 180.f, out + EPS_S);
        in(colour, "colour", 0.f, 1000.f);
    }
};
const Tuning::Table<LowSun> g_low_sun{"engine_low_sun"};
} // namespace

SDaSun stock_sun(float fGameTime, float azimuth)
{
    float g = (360.0f / 365.25f) * (g_stock_sun->day + fGameTime / DAY_LENGTH);

    g = deg2rad(g);

    // Declination
    float D = 0.396372f - 22.91327f * _cos(g) + 4.02543f * _sin(g) - 0.387205f * _cos(2 * g) + 0.051967f * _sin(2 * g) -
        0.154527f * _cos(3 * g) + 0.084798f * _sin(3 * g);

    // Now calculate the time correction for solar angle:
    float TC =
        0.004297f + 0.107029f * _cos(g) - 1.837877f * _sin(g) - 0.837378f * _cos(2 * g) - 2.340475f * _sin(2 * g);

    // IN degrees
    float const Longitude = g_stock_sun->longitude;

    float SHA = (fGameTime / (DAY_LENGTH / 24) - 12) * 15 + Longitude + TC;

    // Need this to correctly determine SHA sign
    if (SHA > 180)
        SHA -= 360;
    if (SHA < -180)
        SHA += 360;

    // IN degrees
    float const Latitude = g_stock_sun->latitude;
    float const LatitudeR = deg2rad(Latitude);

    // Now we can calculate the Sun Zenith Angle (SZA):
    float cosSZA = _sin(LatitudeR) * _sin(deg2rad(D)) + _cos(LatitudeR) * _cos(deg2rad(D)) * _cos(deg2rad(SHA));

    clamp(cosSZA, -1.0f, 1.0f);

    float SZA = acosf(cosSZA);

    // To finish we will calculate the Azimuth Angle (AZ):
    float cosAZ = 0.f;
    float const sin_SZA = _sin(SZA);
    float const cos_Latitude = _cos(LatitudeR);
    float const sin_SZA_X_cos_Latitude = sin_SZA * cos_Latitude;
    if (!fis_zero(sin_SZA_X_cos_Latitude))
        cosAZ = (_sin(deg2rad(D)) - _sin(LatitudeR) * _cos(SZA)) / sin_SZA_X_cos_Latitude;

    clamp(cosAZ, -1.0f, 1.0f);
    float AZ = acosf(cosAZ) + azimuth;

    if (SHA < 0)
        AZ = 2 * PI - AZ;

    R_ASSERT(_valid(AZ));
    R_ASSERT(_valid(SZA));
    return {AZ, PI / 2 - SZA};
}

std::pair<Fvector3, float> held_over_horizon(const SDaSun& sun)
{
    const LowSun& low = *g_low_sun;
    Fvector3 dir;
    dir.setHP(sun.azimuth, -std::max(sun.elevation, low.out));
    R_ASSERT(_valid(dir));
    return {dir, clampr((sun.elevation - low.out) / (low.full - low.out), 0.f, 1.f)};
}

Fvector3 through_air(const Fvector3& color, std::optional<float> painted, float height)
{
    if (!painted)
        return color;
    // What the air of the sky's model (r3\da_sky_air.h) takes of the light from the zenith, as an exponent, and how many
    // times as long the way from another height is (Kasten and Young, 1989).
    constexpr Fvector3 depth{0.147f, 0.257f, 0.427f};
    const LowSun& low = *g_low_sun;
    const auto way = [&low](float h)
    {
        h = std::max(h, low.full);
        return 1.f / (std::sin(h) + 0.50572f * std::pow(rad2deg(h) + 6.07995f, -1.6364f));
    };
    const float longer = way(height) - way(*painted);
    // (The colours are encoded for the eye, the air's share is of the light itself.)
    const auto share = [&](float d) { return std::exp(-d * longer / 2.2f); };
    const Fvector3 seen{color.x * share(depth.x), color.y * share(depth.y), color.z * share(depth.z)};
    constexpr Fvector3 bright{0.2126f, 0.7152f, 0.0722f};
    const float left = seen.dotproduct(bright);
    if (left < EPS_S)
        return color;
    const float level = color.dotproduct(bright) / left;
    const auto near_to = [level, &low](float now, float written)
    {
        return clampr(now * level, low.colour.x * written, low.colour.y * written);
    };
    return {near_to(seen.x, color.x), near_to(seen.y, color.y), near_to(seen.z, color.z)};
}
} // namespace env
