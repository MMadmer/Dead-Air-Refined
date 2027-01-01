// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Look.h"

#include "xrCore/Tuning.h"

namespace photo
{
namespace
{
struct Lens
{
    float film_height; // how high the picture stands on the film
    float widest_circle;
    void Read(const Tuning::Section& in)
    {
        in(film_height, "film_height", EPS);
        in(widest_circle, "widest_circle");
    }
};
const Tuning::Table<Lens> g_lens{"engine_photo_lens"};
} // namespace

Look g_look;

float Look::WidestCircle() { return g_lens->widest_circle; }

float Look::FocalLength(float fov_degrees)
{
    return 0.5f * g_lens->film_height / std::tan(deg2rad(std::clamp(fov_degrees, 1.f, 170.f)) * 0.5f);
}

float Look::CircleScale(float fov_degrees) const
{
    if (aperture <= 0.f)
        return 0.f;
    const float length = FocalLength(fov_degrees);
    return 0.5f * length * length / (aperture * g_lens->film_height);
}
} // namespace photo
