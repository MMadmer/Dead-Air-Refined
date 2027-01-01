// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Look.h"

namespace photo
{
Look g_look;

float Look::FocalLength(float fov_degrees)
{
    return 0.5f * FilmHeight / std::tan(deg2rad(std::clamp(fov_degrees, 1.f, 170.f)) * 0.5f);
}

float Look::CircleScale(float fov_degrees) const
{
    if (aperture <= 0.f)
        return 0.f;
    const float length = FocalLength(fov_degrees);
    return 0.5f * length * length / (aperture * FilmHeight);
}
} // namespace photo
