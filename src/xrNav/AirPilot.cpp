// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "AirPilot.h"

#include <algorithm>
#include <cmath>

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

// Velocity obstacles (Fiorini and Shiller 1998), each side taking half of the turn where both give way (van den Berg et
// al. 2008): of the courses round the wanted one the best is that which turns little and meets nobody soon.
Fvector evade(const AirSpace& space, const Flyer& self, const Fvector& aim, const std::span<const Flyer> others)
{
    constexpr float horizon = 4.f; // seconds
    constexpr float rings[]{deg2rad(15.f), deg2rad(30.f), deg2rad(50.f), deg2rad(80.f)};
    constexpr u32 courses = 8; // of a ring

    const float speed = self.velocity.magnitude(), distance = self.position.distance_to(aim);
    if (others.empty() || speed < EPS || distance < EPS)
        return aim;
    const Fvector wanted = Fvector().sub(aim, self.position).div(distance);

    const auto meeting = [&](const Fvector& course) {
        float soonest = horizon;
        for (const Flyer& other : others)
        {
            Fvector relative = Fvector().mul(course, speed);
            if (other.yields)
                relative.mul(2.f).sub(self.velocity);
            relative.sub(other.velocity);

            const Fvector between = Fvector().sub(other.position, self.position);
            const float closing = between.dotproduct(relative), reach = self.radius + other.radius;
            if (closing <= 0.f)
                continue;
            const float gap = between.square_magnitude() - reach * reach;
            if (gap <= 0.f)
                return 0.f;
            const float pace = relative.square_magnitude(), under_root = closing * closing - pace * gap;
            if (under_root > 0.f)
                soonest = std::min(soonest, (closing - std::sqrt(under_root)) / pace);
        }
        return soonest;
    };
    const auto risk = [&](const Fvector& course) { return (1.f - meeting(course) / horizon) * PI; };

    float best_price = risk(wanted);
    if (best_price <= 0.f)
        return aim;
    Fvector best = wanted;
    // Of two courses as good as each other the one to the right is taken, so that two who meet go apart.
    Fvector right = Fvector().crossproduct({0.f, 1.f, 0.f}, wanted);
    if (right.square_magnitude() < EPS)
        right.set(1.f, 0.f, 0.f);
    right.normalize();
    const Fvector up = Fvector().crossproduct(wanted, right);
    const float clear = std::min(distance, speed * horizon / 2.f);
    for (const float angle : rings)
    {
        if (angle >= best_price)
            break;
        for (u32 i = 0; i < courses; ++i)
        {
            const float around = PI_MUL_2 * float(i) / float(courses);
            Fvector course = Fvector().mul(wanted, std::cos(angle));
            course.mad(right, std::cos(around) * std::sin(angle)).mad(up, std::sin(around) * std::sin(angle));
            const float price = angle + risk(course);
            if (price < best_price &&
                space.look(self.position, Fvector().mad(self.position, course, clear)) != AirSpace::Sight::Blocked)
            {
                best_price = price;
                best = course;
            }
        }
    }
    return Fvector().mad(self.position, best, distance);
}
} // namespace Nav
