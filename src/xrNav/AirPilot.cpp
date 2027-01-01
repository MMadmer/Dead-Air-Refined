// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "AirPilot.h"

#include "xrCore/Tuning.h"

#include <algorithm>

namespace Nav
{
namespace
{
// configs\engine\air_ways.ltx.
struct AirPassing
{
    float minds_for, looks_ahead;
    u32 tries;
    float same_within, stands_under, open_least;

    void Read(const Tuning::Section& in)
    {
        in(minds_for, "minds_for", .1f);
        in(looks_ahead, "looks_ahead");
        in(tries, "tries");
        in(same_within, "same_within");
        in(stands_under, "stands_under");
        in(open_least, "open_least", .01f);
    }
};
const Tuning::Table<AirPassing> g_air_passing{"engine_air_passing"};
} // namespace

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
    const AirPassing& rules = *g_air_passing;
    const float speed = self.velocity.magnitude(), distance = self.position.distance_to(aim);
    if (others.empty() || speed < EPS || distance < EPS)
        return aim;
    const Fvector wanted = Fvector().sub(aim, self.position).mul(speed / distance);
    Avoidance avoidance(self, rules.minds_for, speed);
    for (const Traveller& other : others)
        avoidance.mind(other);

    const float seconds = std::min(rules.looks_ahead, distance / speed);
    for (u32 i = 0; i < rules.tries; ++i)
    {
        const Fvector velocity = avoidance.velocity(wanted);
        const float pace = velocity.magnitude();
        if (velocity.similar(wanted, speed * rules.same_within) || pace < speed * rules.stands_under)
            break;
        const Fvector course = Fvector().mul(velocity, 1.f / pace);
        const auto is_open = [&](const float part) {
            return space.look(self.position, Fvector().mad(self.position, velocity, seconds * part)) != AirSpace::Sight::Blocked;
        };
        if (is_open(1.f))
            return Fvector().mad(self.position, course, distance);
        float part = .5f;
        while (part > rules.open_least && !is_open(part))
            part /= 2.f;
        avoidance.hold_back(course, pace * part);
    }
    return aim;
}
} // namespace Nav
