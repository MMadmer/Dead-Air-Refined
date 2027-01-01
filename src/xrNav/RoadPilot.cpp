// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "RoadPilot.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>

namespace Nav
{
namespace
{
// configs\engine\vehicle_steering.ltx.
struct Steering
{
    float slowest, stands, arrived, speed_within, speed_about, brakes, brakes_after, wheels_lag, turning_least, arc_ahead,
        back_within, waits_off, slows_off, slows_least;

    void Read(const Tuning::Section& in)
    {
        in(slowest, "slowest");
        in(stands, "stands");
        in(arrived, "arrived");
        in(speed_within, "speed_within", .01f);
        in(speed_about, "speed_about");
        in(brakes, "brakes", .01f, 1.f);
        in(brakes_after, "brakes_after", 0.f);
        in(wheels_lag, "wheels_lag");
        in(turning_least, "turning_least");
        in(arc_ahead, "arc_ahead", .01f);
        in(back_within, "back_within", .01f);
        in(waits_off, "waits_off");
        in(slows_off, "slows_off");
        in(slows_least, "slows_least");
    }
};
const Tuning::Table<Steering> g_steering{"engine_vehicle_steering"};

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
    const Steering& rules = *g_steering;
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
            speed = std::min(speed, std::max(turning * rules.wheels_lag / change, rules.turning_least));
        const float length = point.pose.distance_to(next.pose);
        point.speed = after = std::min(speed, std::sqrt(after * after + 2.f * rules.brakes * vehicle.slows_down * length));
    }
}

Driving drive_along(const Vehicle& vehicle, const std::span<const RoadPoint> line, u32& point, const RoadPose& at,
    const float speed, const float curvature)
{
    const Steering& rules = *g_steering;
    float share = 0.f;
    for (;;)
    {
        if (size_t(point) + 1 >= line.size())
            return {.curvature = curvature, .is_there = std::abs(speed) < rules.stands};
        share = share_of(line, point, at);
        const bool stops = size_t(point) + 2 == line.size() || turns_back(line, point + 1);
        const float left = (1.f - share) * line[point].pose.distance_to(line[point + 1].pose);
        if (stops ? left > rules.arrived : share < 1.f)
            break;
        // Where it goes the other way it has to stand first.
        if (stops && std::abs(speed) > rules.stands)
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
    const float ahead = std::abs(speed) * vehicle.wheels / rules.arc_ahead, reach = rules.back_within * vehicle.base;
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
    if (std::abs(speed) < rules.stands && off > rules.waits_off)
        return driving;
    // What it is told now it does a while later.
    const float allowed = std::max(std::min(speed_after(line, point, share, 0.f),
                                       speed_after(line, point, share, std::abs(speed) * rules.speed_within)),
        rules.slowest);
    driving.speed = direction *
        std::max(allowed * (1.f - std::clamp(off - rules.slows_off, 0.f, 1.f)), rules.slowest * rules.slows_least);
    return driving;
}

float speed_within(const Vehicle& vehicle, const float metres)
{
    const float gone = vehicle.slows_down * g_steering->brakes_after;
    return std::sqrt(gone * gone + 2.f * vehicle.slows_down * std::max(metres, 0.f)) - gone;
}

ControlIntent pedals(const Vehicle& vehicle, const Driving& driving, const float speed)
{
    const Steering& rules = *g_steering;
    ControlIntent intent;
    intent.steer = std::clamp(-std::atan(driving.curvature * vehicle.base) / std::atan(vehicle.base / vehicle.turn), -1.f, 1.f);
    if (driving.speed == 0.f && std::abs(speed) < rules.stands)
    {
        intent.held |= ControlIntent::Handbrake;
        return intent;
    }
    const float change = driving.speed - speed;
    if (std::abs(change) < rules.speed_about)
        return intent;
    const auto pedal = [&](const bool slows) {
        return std::min(std::abs(change) / rules.speed_within / (slows ? vehicle.slows_down : vehicle.speeds_up), 1.f);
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
