// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "env/SunLight.h"

#include "env/Weather.h"

namespace env
{
namespace
{
// The light goes out between these heights over the horizon and never comes from under the lower one: shadows have no end
// there.
constexpr float sun_out = 1.f * PI / 180.f, sun_full = 3.f * PI / 180.f;
} // namespace

SDaSun stock_sun(float fGameTime, float azimuth)
{
    float g = (360.0f / 365.25f) * (180.0f + fGameTime / DAY_LENGTH);

    g = deg2rad(g);

    // Declination
    float D = 0.396372f - 22.91327f * _cos(g) + 4.02543f * _sin(g) - 0.387205f * _cos(2 * g) + 0.051967f * _sin(2 * g) -
        0.154527f * _cos(3 * g) + 0.084798f * _sin(3 * g);

    // Now calculate the time correction for solar angle:
    float TC =
        0.004297f + 0.107029f * _cos(g) - 1.837877f * _sin(g) - 0.837378f * _cos(2 * g) - 2.340475f * _sin(2 * g);

    // IN degrees
    float Longitude = -30.4f;

    float SHA = (fGameTime / (DAY_LENGTH / 24) - 12) * 15 + Longitude + TC;

    // Need this to correctly determine SHA sign
    if (SHA > 180)
        SHA -= 360;
    if (SHA < -180)
        SHA += 360;

    // IN degrees
    float const Latitude = 50.27f;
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
    Fvector3 dir;
    dir.setHP(sun.azimuth, -std::max(sun.elevation, sun_out));
    R_ASSERT(_valid(dir));
    return {dir, clampr((sun.elevation - sun_out) / (sun_full - sun_out), 0.f, 1.f)};
}

Fvector3 through_air(const Fvector3& color, std::optional<float> painted, float height)
{
    if (!painted)
        return color;
    // What the air of the sky's model (r3\da_sky_air.h) takes of the light from the zenith, as an exponent, and how many
    // times as long the way from another height is (Kasten and Young, 1989).
    constexpr Fvector3 depth{0.147f, 0.257f, 0.427f};
    const auto way = [](float h)
    {
        h = std::max(h, sun_full);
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
    const auto near_to = [level](float now, float written) { return clampr(now * level, 0.5f * written, 2.f * written); };
    return {near_to(seen.x, color.x), near_to(seen.y, color.y), near_to(seen.z, color.z)};
}
} // namespace env
