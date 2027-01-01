// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Leap.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>

namespace Nav
{
namespace
{
// configs\engine\climbing.ltx.
struct LeapRules
{
    float shortest, wall;

    void Read(const Tuning::Section& in)
    {
        in(shortest, "shortest", .001f);
        in(wall, "wall");
    }
};
const Tuning::Table<LeapRules> g_leap_rules{"engine_climb_leaps"};
} // namespace

Leap::Leap(const SurfacePlace& from, const SurfacePlace& to, const float gravity, const float duration)
    : m_from(from), m_to(to), m_gravity(gravity), m_duration(duration),
      m_velocity(Fvector().sub(to.position, from.position).mul(1.f / duration))
{
    m_velocity.y += .5f * gravity * duration;
}

std::optional<Leap> Leap::least(const SurfacePlace& from, const SurfacePlace& to, const float gravity)
{
    const Fvector way = Fvector().sub(to.position, from.position);
    float low = g_leap_rules->shortest, high = flt_max;

    // Along a normal the body has gone so far in the time, and falls as much of its weight as lies there. `leaves` is 1
    // where the speed at the beginning has to be away from the surface, -1 where the one at the end has to be into it.
    const auto bound = [&](const Fvector& normal, const float leaves) {
        constexpr float level = 1e-3f;
        const float away = leaves * way.dotproduct(normal), weight = .5f * gravity * normal.y;
        if (std::abs(weight) < level * gravity)
        {
            if (away < 0.f)
                high = 0.f;
        }
        else if (weight > 0.f)
        {
            if (away < 0.f)
                low = std::max(low, std::sqrt(-away / weight));
        }
        else if (away <= 0.f)
            high = 0.f;
        else
            high = std::min(high, std::sqrt(away / -weight));
    };
    bound(from.up, 1.f);
    bound(to.up, -1.f);
    if (low > high)
        return std::nullopt;

    const float cheapest = std::sqrt(2.f * way.magnitude() / gravity);
    return Leap(from, to, gravity, std::clamp(cheapest, low, high));
}

Leap Leap::fall(const SurfacePlace& from, const SurfacePlace& to, const float gravity)
{
    const float deep = std::max(from.position.y - to.position.y, 0.f);
    return {from, to, gravity, std::max(std::sqrt(2.f * deep / gravity), g_leap_rules->shortest)};
}

Fvector Leap::at(const float time) const
{
    Fvector place = Fvector().mad(m_from.position, m_velocity, time);
    place.y -= .5f * m_gravity * time * time;
    return place;
}

Fvector Leap::velocity(const float time) const { return {m_velocity.x, m_velocity.y - m_gravity * time, m_velocity.z}; }

Fvector Leap::up(const float time) const
{
    const Fvector &begin = m_from.up, &end = m_to.up;
    const float cosine = std::clamp(begin.dotproduct(end), -1.f, 1.f);
    const float share = std::clamp(time / m_duration, 0.f, 1.f);
    Fvector across = Fvector().mad(end, begin, -cosine);
    if (across.square_magnitude() < 1e-6f)
    {
        if (cosine > 0.f)
            return end;
        // From a wall to the one across it has its feet down half-way; over onto its back it rolls about the way it goes.
        if (std::abs(begin.y) < g_leap_rules->wall)
            across = Fvector().mad(Fvector{0.f, 1.f, 0.f}, begin, -begin.y);
        else
        {
            Fvector ahead = Fvector().sub(m_to.position, m_from.position);
            ahead.mad(begin, -ahead.dotproduct(begin));
            if (ahead.square_magnitude() < 1e-6f)
                ahead.crossproduct(begin, Fvector{1.f, 0.f, 0.f});
            across.crossproduct(ahead, begin);
        }
    }
    across.normalize();
    const float angle = share * std::acos(cosine);
    return Fvector().mul(begin, std::cos(angle)).mad(across, std::sin(angle)).normalize();
}
} // namespace Nav
