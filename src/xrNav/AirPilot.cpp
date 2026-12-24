// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "AirPilot.h"

#include <algorithm>

namespace Nav
{
Aim aim_along(const AirSpace& space, const PathView line, const Fvector& from, u32& point, const float distance)
{
    VERIFY(point + 1 < line.size());
    // How much of a piece of the line is behind the body.
    const auto passed = [&](const u32 piece) {
        const Fvector way = Fvector().sub(line[piece + 1].position, line[piece].position);
        const float length = way.square_magnitude();
        return length > EPS ? Fvector().sub(from, line[piece].position).dotproduct(way) / length : 1.f;
    };
    float part = passed(point);
    while (part >= 1.f && point + 2 < line.size())
        part = passed(++point);
    const Fvector beside = Fvector().lerp(line[point].position, line[point + 1].position, std::clamp(part, 0.f, 1.f));

    for (float reach = std::max(distance, space.voxel());; reach /= 2.f)
    {
        u32 piece = point;
        const Fvector place = ahead(line, beside, piece, reach);
        if (reach > space.voxel() && space.look(from, place) == AirSpace::Sight::Blocked)
            continue;
        const u32 next = std::min(piece + 1, u32(line.size()) - 1);
        return {place, from.distance_to(place) + place.distance_to(line[next].position) + length_from(line, next)};
    }
}

Fvector evade(const AirSpace& space, const Traveller& self, const Fvector& aim, const std::span<const Traveller> others)
{
    constexpr float horizon = 4.f, looks_ahead = 2.f; // seconds
    constexpr u32 tries = 5;

    const float speed = self.velocity.magnitude(), distance = self.position.distance_to(aim);
    if (others.empty() || speed < EPS || distance < EPS)
        return aim;
    const Fvector wanted = Fvector().sub(aim, self.position).mul(speed / distance);
    Avoidance avoidance(self, horizon, speed);
    for (const Traveller& other : others)
        avoidance.mind(other);

    const float seconds = std::min(looks_ahead, distance / speed);
    for (u32 i = 0; i < tries; ++i)
    {
        const Fvector velocity = avoidance.velocity(wanted);
        const float pace = velocity.magnitude();
        if (velocity.similar(wanted, speed * .001f) || pace < speed * .01f)
            break;
        const Fvector course = Fvector().mul(velocity, 1.f / pace);
        const auto is_open = [&](const float part) {
            return space.look(self.position, Fvector().mad(self.position, velocity, seconds * part)) != AirSpace::Sight::Blocked;
        };
        if (is_open(1.f))
            return Fvector().mad(self.position, course, distance);
        float part = .5f;
        while (part > .1f && !is_open(part))
            part /= 2.f;
        avoidance.hold_back(course, pace * part);
    }
    return aim;
}
} // namespace Nav
