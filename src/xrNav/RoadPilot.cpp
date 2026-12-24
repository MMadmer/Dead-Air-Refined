// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "RoadPilot.h"

#include <algorithm>
#include <cmath>

namespace Nav
{
namespace
{
constexpr float Slowest = .35f; // metres a second it still gets anywhere with
constexpr float Stands = .3f; // and less than that is none
constexpr float Arrived = .1f; // metres
constexpr float Within = .5f; // seconds, in which it is to have the speed
constexpr float Eased = .75f; // of the brakes, by which a line is planned: the rest is for what goes otherwise

bool turns_back(const std::span<const RoadPoint> line, const u32 point)
{
    return point + 1 < line.size() && line[point + 1].backwards != line[point].backwards;
}

// The share of the piece after a point it has gone, less than zero before it and more than one past it.
float share_of(const std::span<const RoadPoint> line, const u32 point, const RoadPose& at)
{
    const RoadPose &a = line[point].pose, &b = line[point + 1].pose;
    const float x = b.x - a.x, z = b.z - a.z, square = x * x + z * z;
    return square > EPS ? ((at.x - a.x) * x + (at.z - a.z) * z) / square : 1.f;
}

// The speed the line lets it have some metres after a place on it: none where it ends or goes the other way.
float speed_after(const std::span<const RoadPoint> line, u32 point, const float share, const float metres)
{
    for (float left = metres + share * line[point].pose.distance_to(line[point + 1].pose);; ++point)
    {
        const RoadPoint &begin = line[point], &end = line[point + 1];
        const float length = begin.pose.distance_to(end.pose);
        if (left < length) // it speeds up and slows down evenly
            return std::sqrt(std::lerp(begin.speed * begin.speed, end.speed * end.speed, left / length));
        if (size_t(point) + 2 >= line.size() || turns_back(line, point + 1))
            return 0.f;
        left -= length;
    }
}
} // namespace

void set_speeds(const Vehicle& vehicle, const std::span<RoadPoint> line)
{
    constexpr float lag = 1.6f; // metres the wheels may take to a new arc
    const float turning = 2.f / (vehicle.turn * vehicle.wheels); // of the curvature in a second
    float after = 0.f;
    for (size_t i = line.size(); i-- > 0;)
    {
        RoadPoint& point = line[i];
        if (i + 1 == line.size() || (i && line[i + 1].backwards != point.backwards))
        {
            point.speed = after = 0.f;
            continue;
        }
        const RoadPoint& next = line[i + 1];
        const float before = i ? point.curvature : next.curvature, sharpest = std::max(std::abs(before), std::abs(next.curvature));
        float speed = next.backwards ? vehicle.backwards : vehicle.fastest;
        if (sharpest > 0.f)
            speed = std::min(speed, std::sqrt(vehicle.sideways / sharpest));
        if (const float change = std::abs(next.curvature - before); change > 0.f)
            speed = std::min(speed, std::max(turning * lag / change, 1.f));
        const float length = point.pose.distance_to(next.pose);
        point.speed = after = std::min(speed, std::sqrt(after * after + 2.f * Eased * vehicle.slows_down * length));
    }
}

Driving drive_along(const Vehicle& vehicle, const std::span<const RoadPoint> line, u32& point, const RoadPose& at,
    const float speed, const float curvature)
{
    float share = 0.f;
    for (;;)
    {
        if (size_t(point) + 1 >= line.size())
            return {.curvature = curvature, .is_there = std::abs(speed) < Stands};
        share = share_of(line, point, at);
        const bool stops = size_t(point) + 2 == line.size() || turns_back(line, point + 1);
        const float left = (1.f - share) * line[point].pose.distance_to(line[point + 1].pose);
        if (stops ? left > Arrived : share < 1.f)
            break;
        // Where it goes the other way it has to stand first.
        if (stops && std::abs(speed) > Stands)
            return {.curvature = curvature};
        ++point;
    }

    // Where it is on the line, and how it stands to it.
    const RoadPoint &begin = line[point], &end = line[point + 1];
    share = std::clamp(share, 0.f, 1.f);
    const float x = begin.pose.x + (end.pose.x - begin.pose.x) * share, z = begin.pose.z + (end.pose.z - begin.pose.z) * share;
    const float heading = begin.pose.heading + turned(begin.pose.heading, end.pose.heading) * share;
    const float aside = (at.z - z) * std::cos(heading) - (at.x - x) * std::sin(heading);
    const float askew = turned(heading, at.heading);
    const float direction = end.backwards ? -1.f : 1.f;

    // The arc of the line where the vehicle is by the time the wheels have turned, and back to the line within about so
    // many metres.
    const float ahead = std::abs(speed) * vehicle.wheels / 6.f, reach = .6f * vehicle.base;
    u32 there = point;
    for (float left = ahead + share * begin.pose.distance_to(end.pose);
         size_t(there) + 2 < line.size() && !turns_back(line, there + 1); ++there)
    {
        left -= line[there].pose.distance_to(line[there + 1].pose);
        if (left < 0.f)
            break;
    }
    const float wanted = line[there + 1].curvature - aside / (reach * reach) - direction * 2.f * askew / reach;
    const float tightest = 1.f / vehicle.turn;

    Driving driving{.curvature = std::clamp(wanted, -tightest, tightest), .aside = aside};
    // It waits for its wheels.
    const float off = std::abs(driving.curvature - curvature) * vehicle.turn;
    if (std::abs(speed) < Stands && off > .5f)
        return driving;
    // What it is told now it does a while later.
    const float allowed = std::max(
        std::min(speed_after(line, point, share, 0.f), speed_after(line, point, share, std::abs(speed) * Within)), Slowest);
    driving.speed = direction * std::max(allowed * (1.f - std::clamp(off - .15f, 0.f, 1.f)), Slowest * .5f);
    return driving;
}

float speed_within(const Vehicle& vehicle, const float metres)
{
    constexpr float moment = .7f; // seconds
    const float gone = vehicle.slows_down * moment;
    return std::sqrt(gone * gone + 2.f * vehicle.slows_down * std::max(metres, 0.f)) - gone;
}

ControlIntent pedals(const Vehicle& vehicle, const Driving& driving, const float speed)
{
    constexpr float near_enough = .05f; // metres a second

    ControlIntent intent;
    intent.steer = std::clamp(-std::atan(driving.curvature * vehicle.base) / std::atan(vehicle.base / vehicle.turn), -1.f, 1.f);
    if (driving.speed == 0.f && std::abs(speed) < Stands)
    {
        intent.held |= ControlIntent::Handbrake;
        return intent;
    }
    const float change = driving.speed - speed;
    if (std::abs(change) < near_enough)
        return intent;
    const auto pedal = [&](const bool slows) {
        return std::min(std::abs(change) / Within / (slows ? vehicle.slows_down : vehicle.speeds_up), 1.f);
    };
    if (change > 0.f)
        intent.throttle = pedal(speed < 0.f);
    else
        intent.brake = pedal(speed > 0.f);
    return intent;
}

float curvature_of(const Vehicle& vehicle, const float steer)
{
    return -std::tan(steer * std::atan(vehicle.base / vehicle.turn)) / vehicle.base;
}
} // namespace Nav
