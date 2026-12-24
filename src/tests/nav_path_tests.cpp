// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a body follows a path (xrNav/Path.h).
#include "xrCore/xrCore.h"

#include "check.h"

#include "xrNav/Path.h"

#include <vector>

namespace
{
// The step of a walker as the release 1.6.8 took it, over the same points.
struct Reference
{
    Fvector place, direction;
    u32 point;
    float length, rest;
};

Reference reference_step(const std::vector<Nav::PathPoint>& path, Fvector place, u32 point, float dist)
{
    while (point < path.size() - 2)
    {
        const Fvector& cur_point = path[point].position;
        const Fvector& next_point = path[point + 1].position;
        const float to_cur = place.distance_to(cur_point), to_next = place.distance_to(next_point);
        if (!((to_cur > cur_point.distance_to(next_point)) && (to_cur > to_next)))
            break;
        ++point;
    }
    Fvector target = path[point + 1].position;
    Fvector dir_to_target = Fvector().sub(target, place);
    float dist_to_target = dir_to_target.magnitude();
    while (dist > dist_to_target)
    {
        place.set(target);
        dist -= dist_to_target;
        ++point;
        if (point + 1 >= path.size())
        {
            dist = 0.f;
            break;
        }
        target.set(path[point + 1].position);
        dir_to_target.sub(target, place);
        dist_to_target = dir_to_target.magnitude();
    }
    return {place, dir_to_target, point, dist_to_target, dist};
}

std::vector<Nav::PathPoint> random_path(tests::Random& random, u32 count)
{
    std::vector<Nav::PathPoint> path(count);
    Fvector at{random(-50.f, 50.f), random(-5.f, 5.f), random(-50.f, 50.f)};
    for (Nav::PathPoint& point : path)
    {
        point = {at, 0, 0};
        // Some points stand on the one before.
        if (random.below(8))
            at.add(Fvector{random(-1.5f, 1.5f), random(-.3f, .3f), random(-1.5f, 1.5f)});
    }
    return path;
}

bool same(const Fvector& a, const Fvector& b) { return !memcmp(&a, &b, sizeof(a)); }
} // namespace

TEST(nav, a_step_along_a_path_is_the_walkers)
{
    tests::Random random{21};
    u32 wrong = 0, ends = 0;
    for (int i = 0; i < 20000; ++i)
    {
        const std::vector<Nav::PathPoint> path = random_path(random, 2 + random.below(20));
        const u32 first = random.below(u32(path.size()) - 1);
        const float distance = random(0.f, i % 4 ? .5f : 12.f);
        const Fvector from = Fvector().add(path[first].position, Fvector{random(-.4f, .4f), 0.f, random(-.4f, .4f)});
        const Reference expected = reference_step(path, from, first, distance);
        u32 point = first;
        const Nav::Step step = Nav::advance(path, from, point, distance);
        ends += point + 1 == path.size();
        wrong += point != expected.point || !same(step.position, expected.place) || !same(step.direction, expected.direction) ||
            step.length != expected.length || step.rest != expected.rest;
    }
    CHECK(!wrong && ends > 100, "%u steps differ, %u reach the end", wrong, ends);
}

TEST(nav, a_target_carries_the_way_up_of_its_point)
{
    const Fvector wall{-1.f, 0.f, 0.f};
    const std::vector<Nav::PathPoint> path{{{0.f, 0.f, 0.f}, 0, 0}, {{2.f, 0.f, 0.f}, 0, 0}, {{2.f, 3.f, 0.f}, 0, 0, wall}};
    u32 point = 0;
    Nav::Step step = Nav::advance(path, path.front().position, point, .5f);
    MotionTarget target = Nav::target_of(step, path, point, 1.5f);
    CHECK(point == 0 && target.point.similar({.5f, 0.f, 0.f}) && same(target.up, {0.f, 1.f, 0.f}));
    CHECK(target.speed == 1.5f && !target.last);
    step = Nav::advance(path, target.point, point, 2.f);
    target = Nav::target_of(step, path, point, 1.5f);
    CHECK(point == 1 && target.point.similar({2.f, .5f, 0.f}) && same(target.up, wall) && target.last);
    // Nothing leads past the end.
    step = Nav::advance(path, target.point, point, 100.f);
    target = Nav::target_of(step, path, point, 1.5f);
    CHECK(point == 2 && same(target.point, path.back().position) && target.last);
}

TEST(nav, the_way_ahead_ends_with_the_path)
{
    const std::vector<Nav::PathPoint> path{{{0.f, 0.f, 0.f}, 0, 0}, {{2.f, 0.f, 0.f}, 0, 0}, {{2.f, 0.f, 3.f}, 0, 0}};
    CHECK_NEAR(Nav::length_from(path, 0), 5.f, 1e-6f);
    CHECK_NEAR(Nav::length_from(path, 1), 3.f, 1e-6f);
    CHECK(Nav::length_from(path, 2) == 0.f && Nav::length_from({}, 0) == 0.f);
    const auto ahead = [&](float distance, u32 expected) {
        u32 point = 0;
        const Fvector place = Nav::ahead(path, {.5f, 0.f, 0.f}, point, distance);
        CHECK(point == expected, "point %u after %.1f", point, distance);
        return place;
    };
    CHECK(ahead(1.f, 0).similar({1.5f, 0.f, 0.f}));
    CHECK(ahead(2.5f, 1).similar({2.f, 0.f, 1.f}));
    CHECK(ahead(4.5f, 2).similar({2.f, 0.f, 3.f}));
    CHECK(ahead(9.f, 2).similar({2.f, 0.f, 3.f}));
}
