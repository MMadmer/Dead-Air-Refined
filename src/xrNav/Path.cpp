// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Path.h"

#include "xrCore/_vector3d_ext.h"

namespace Nav
{
Step advance(const PathView path, const Fvector& from, u32& point, const float distance)
{
    VERIFY(point + 1 < path.size());
    while (point + 2 < path.size())
    {
        const Fvector& passed = path[point].position;
        const Fvector& next = path[point + 1].position;
        const float to_passed = from.distance_to(passed);
        if (!(to_passed > passed.distance_to(next) && to_passed > from.distance_to(next)))
            break;
        ++point;
    }

    Step step{from, {}, 0.f, distance};
    const auto aim = [&] {
        step.direction.sub(path[point + 1].position, step.position);
        step.length = step.direction.magnitude();
    };
    aim();
    while (step.rest > step.length)
    {
        step.position = path[point + 1].position;
        step.rest -= step.length;
        ++point;
        if (point + 1 >= path.size())
        {
            step.rest = 0.f;
            break;
        }
        aim();
    }
    return step;
}

MotionTarget target_of(const Step& step, const PathView path, const u32 point, const float speed)
{
    const u32 next = std::min(point + 1, u32(path.size()) - 1);
    MotionTarget target;
    target.point.add(step.position, step.motion());
    target.up = path[next].up;
    target.speed = speed;
    target.mode = path[next].mode;
    target.last = next + 1 == path.size();
    return target;
}

Fvector up_at(const PathView path, const u32 point, const Fvector& place)
{
    const u32 next = point + 1;
    if (next >= path.size())
        return path.back().up;
    const Fvector way = path[next].position - path[point].position;
    const float length = way.square_magnitude();
    const float part = length > EPS ? std::clamp(way.dotproduct(place - path[point].position) / length, 0.f, 1.f) : 1.f;
    const Fvector up = Fvector().lerp(path[point].up, path[next].up, part);
    const float size = up.magnitude();
    return size > EPS_L ? up / size : path[next].up;
}

Fvector ahead(const PathView path, const Fvector& from, u32& point, float distance)
{
    if (path.empty())
        return from;

    const u32 last = u32(path.size()) - 1;
    const auto between = [&](const Fvector& start, const Fvector& end) {
        if (end.similar(start))
            return end;
        Fvector result;
        result.sub(end, start);
        result.normalize();
        result.mul(distance);
        result.add(start);
        return result;
    };

    if (point == last)
        return path.back().position;

    const float to_next = from.distance_to(path[point + 1].position);
    if (to_next >= distance)
        return between(from, path[point + 1].position);
    distance -= to_next;
    ++point;

    for (; point < last; ++point)
    {
        const float length = path[point].position.distance_to(path[point + 1].position);
        if (length > distance)
            return between(path[point].position, path[point + 1].position);
        distance -= length;
    }
    return path.back().position;
}

float length_from(const PathView path, const u32 point)
{
    float length = 0.f;
    for (size_t i = size_t(point) + 1; i < path.size(); ++i)
        length += path[i - 1].position.distance_to(path[i].position);
    return length;
}
} // namespace Nav
