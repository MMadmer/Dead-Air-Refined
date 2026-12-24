// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a body follows a path (xrNav/Path.h).
#include "xrCore/xrCore.h"

#include "check.h"

#include "xrNav/Crossing.h"
#include "xrNav/Path.h"

#include "xrCore/XMS/xms_level_things.h"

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

TEST(nav, a_crossing_leads_from_one_end_of_its_link_to_the_other)
{
    using XMS::ELevelLink;
    constexpr float gravity = 19.62f;
    const Fvector from{1.f, 2.f, 3.f};
    const Fvector ends[] = {{5.f, 2.f, 3.f}, {2.f, 6.f, 4.f}, {1.5f, -7.f, 3.f}, {1.f, 5.f, 3.f}, from};
    for (const ELevelLink kind :
        {ELevelLink::Jump, ELevelLink::Drop, ELevelLink::Ladder, ELevelLink::Door, ELevelLink::Takeoff, ELevelLink::Climb})
        for (const Fvector& to : ends)
        {
            const Nav::Crossing crossing(kind, from, to, 3.f, gravity);
            CHECK(crossing.duration() > 0.f && same(crossing.at(0.f), from) && same(crossing.at(crossing.duration()), to));
            CHECK(same(crossing.at(crossing.duration() * 2.f), to) && crossing.may_wait() == (kind == ELevelLink::Door));
            // No step of it is a leap of its own.
            Fvector last = from;
            float longest = 0.f;
            for (int i = 1; i <= 1000; ++i)
            {
                const Fvector place = crossing.at(crossing.duration() * float(i) / 1000.f);
                longest = std::max(longest, place.distance_to(last));
                last = place;
            }
            const float fastest = 3.f + _sqrt(2.f * gravity * _abs(to.y - from.y)) + gravity * crossing.duration();
            CHECK(longest <= fastest * crossing.duration() / 1000.f * 1.01f, "kind %u: %f", u32(kind), longest);
        }

    // Thrown: over the gap in an arc, and down as things fall.
    const Nav::Crossing jump(ELevelLink::Jump, from, ends[0], 4.f, gravity);
    CHECK_NEAR(jump.duration(), 1.f, 1e-5f);
    CHECK_NEAR(jump.at(.5f).y, 2.f + gravity / 8.f, 1e-4f);
    const Nav::Crossing drop(ELevelLink::Drop, from, {1.5f, -7.f, 3.f}, 3.f, gravity);
    CHECK_NEAR(drop.at(.5f).y, 2.f - gravity / 8.f, 1e-3f);
    // A leap up comes down on the ledge.
    const Nav::Crossing up(ELevelLink::Jump, from, ends[1], 30.f, gravity);
    CHECK(up.at(up.duration() * .99f).y <= 6.001f && up.at(up.duration() * .5f).y > 4.f);

    // A ladder up is the wall first, down the edge first.
    const Nav::Crossing climb(ELevelLink::Ladder, from, ends[1], 3.f, gravity), descent(ELevelLink::Ladder, ends[1], from, 3.f, gravity);
    CHECK_NEAR(climb.at(1.f).y, 3.f, 1e-4f);
    CHECK(climb.at(1.f).x == from.x && climb.at(1.f).z == from.z);
    CHECK_NEAR(descent.at(descent.duration() - 1.f).y, 3.f, 1e-4f);
    CHECK_NEAR(descent.at(descent.duration() - 1.f).x, from.x, 1e-5f);
}

TEST(nav, a_link_is_of_the_kind_its_word_names)
{
    XMS::ELevelLink kind{};
    CHECK(XMS::LevelLinkKind("jump", kind) && kind == XMS::ELevelLink::Jump);
    CHECK(XMS::LevelLinkKind("climb", kind) && kind == XMS::ELevelLink::Climb);
    CHECK(!XMS::LevelLinkKind("leap", kind) && !XMS::LevelLinkKind("", kind) && !XMS::LevelLinkKind(nullptr, kind));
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

TEST(nav, a_body_leans_from_one_way_up_to_the_next)
{
    const Fvector wall{-1.f, 0.f, 0.f};
    const std::vector<Nav::PathPoint> path{{{0.f, 0.f, 0.f}, 0, 0}, {{2.f, 0.f, 0.f}, 0, 0},
        {{2.f, 2.f, 0.f}, 0, 0, wall, Locomotion::Surface}, {{2.f, 0.f, 0.f}, 0, 0, {1.f, 0.f, 0.f}, Locomotion::Forced}};
    CHECK(Nav::up_at(path, 0, {1.f, 0.f, 0.f}).similar({0.f, 1.f, 0.f}));
    CHECK(Nav::up_at(path, 1, path[1].position).similar({0.f, 1.f, 0.f}));
    CHECK(Nav::up_at(path, 1, {2.f, 1.f, 0.f}).similar({-_sqrt(.5f), _sqrt(.5f), 0.f}));
    CHECK(Nav::up_at(path, 1, {2.f, 9.f, 0.f}).similar(wall), "past the point it is that of the point");
    CHECK(Nav::up_at(path, 2, {2.f, 1.f, 0.f}).similar({1.f, 0.f, 0.f}), "from one to its opposite there is no way between");
    CHECK(Nav::up_at(path, 3, {}).similar({1.f, 0.f, 0.f}), "nothing follows the last");

    u32 point = 0;
    const auto mode_after = [&](const float distance) {
        point = 0;
        const Nav::Step step = Nav::advance(path, path.front().position, point, distance);
        return Nav::target_of(step, path, point, 1.f).mode;
    };
    CHECK(mode_after(1.f) == Locomotion::Walk && mode_after(3.f) == Locomotion::Surface && mode_after(5.f) == Locomotion::Forced);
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
