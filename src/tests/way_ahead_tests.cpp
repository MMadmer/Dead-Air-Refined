// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The way a body has before it: how its speed rises, falls in time for a slow corner and ends on the point, alike at any
// number of frames a second.
#include "xrCore/xrCore.h"

#include "xrGame/creature/way_ahead.h"

#include "check.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

namespace
{
constexpr way::Pull man{6.f, 8.f};

// Along Z: the length of each piece and the speed it allows.
way::Ahead road(const std::initializer_list<std::pair<float, float>> pieces, const bool ends = true)
{
    way::Ahead ahead;
    float along = 0.f;
    for (const auto& [length, speed] : pieces)
    {
        ahead.points[ahead.count++] = {{0.f, 0.f, along}, along, speed};
        along += length;
    }
    ahead.points[ahead.count++] = {{0.f, 0.f, along}, along, 0.f};
    ahead.ends = ends;
    return ahead;
}

way::State gone(const way::Ahead& ahead, way::State state, const way::Pull& pull, const float seconds, const u32 frames)
{
    for (u32 frame = 0; frame < frames; ++frame)
        state = way::advance(ahead, state, pull, seconds / float(frames));
    return state;
}
} // namespace

TEST(way_ahead, a_speed_rises_and_falls_as_told)
{
    const way::Ahead ahead = road({{10.f, 2.5f}});
    const way::State early = way::advance(ahead, {}, man, 0.2f);
    CHECK_NEAR(early.speed, 1.2f, 1e-4f);
    CHECK_NEAR(early.along, 0.12f, 1e-4f);
    const way::State steady = way::advance(ahead, {}, man, 1.f);
    CHECK_NEAR(steady.speed, 2.5f, 1e-4f);
    // 2.5 / 6 s to get up to it, and the rest at it.
    CHECK_NEAR(steady.along, 0.5f * 2.5f * 2.5f / 6.f + 2.5f * (1.f - 2.5f / 6.f), 1e-3f);
    // On the way down: this far before the end the speed is what 8 m/s2 take to nothing.
    const way::State late = way::advance(ahead, {9.8f, 2.5f}, man, 0.f);
    CHECK(late.along == 9.8f && late.speed == 2.5f);
    const way::State down = way::advance(ahead, {10.f - 0.5f * 2.5f * 2.5f / 8.f, 2.5f}, man, 0.1f);
    CHECK_NEAR(down.speed, 1.7f, 5e-3f);
}

TEST(way_ahead, it_stops_on_the_point_and_not_short_of_it)
{
    const way::Ahead ahead = road({{10.f, 2.5f}});
    const double whole = 2.5 / 6.0 + 2.5 / 8.0 + (10.0 - 0.5 * 2.5 * 2.5 / 6.0 - 0.5 * 2.5 * 2.5 / 8.0) / 2.5;
    for (const u32 rate : {7u, 15u, 60u, 144u, 1000u})
    {
        way::State state;
        double seconds = 0.0;
        while (seconds < 20.0 && !(state.along == 10.f && state.speed == 0.f))
        {
            state = way::advance(ahead, state, man, 1.f / float(rate));
            seconds += 1.0 / rate;
            CHECK(state.along <= 10.f && state.speed >= 0.f && state.speed <= 2.5001f);
        }
        CHECK_NEAR(seconds, whole, 1.0 / rate + 0.02, "%u frames a second", rate);
    }
    // From a stand a hand's breadth before the end, too.
    way::State state{9.95f, 0.f};
    state = way::advance(ahead, state, man, 1.f);
    CHECK(state.along == 10.f && state.speed == 0.f);
}

TEST(way_ahead, a_slow_corner_is_met_at_its_speed)
{
    const way::Ahead ahead = road({{4.f, 2.5f}, {0.8f, 0.9f}, {5.f, 2.5f}});
    way::State state;
    float fastest_before = 0.f;
    for (u32 frame = 0; frame < 2000 && state.along < ahead.length(); ++frame)
    {
        state = way::advance(ahead, state, man, 0.005f);
        if (state.along >= 4.f && state.along < 4.8f)
            CHECK(state.speed <= 0.901f, "%g m/s at %g m", state.speed, state.along);
        if (state.along < 4.f)
            fastest_before = std::max(fastest_before, state.speed);
        // Never faster than what still can be taken off before the corner.
        if (state.along < 4.f)
            CHECK(state.speed * state.speed <= 0.81f + 16.f * (4.f - state.along) + 0.01f, "at %g m", state.along);
    }
    CHECK_NEAR(fastest_before, 2.5f, 1e-3f);
    state = way::advance(ahead, state, man, 1.f);
    CHECK(state.along == ahead.length() && state.speed == 0.f);
}

TEST(way_ahead, without_a_pull_it_is_at_once)
{
    const way::Ahead ahead = road({{1.f, 2.f}, {1.f, 0.5f}});
    const way::State first = way::advance(ahead, {}, {}, 0.25f);
    CHECK_NEAR(first.along, 0.5f, 1e-5f);
    CHECK(first.speed == 2.f);
    // Half a second to the corner, a quarter behind it.
    const way::State second = way::advance(ahead, {}, {}, 0.75f);
    CHECK_NEAR(second.along, 1.125f, 1e-5f);
    CHECK(second.speed == 0.5f);
    const way::State last = way::advance(ahead, {}, {}, 5.f);
    CHECK(last.along == 2.f && last.speed == 0.f);
    // One of the two at once: it starts at its speed, and still brakes in time.
    const way::State brakes = way::advance(ahead, {}, {0.f, 8.f}, 5.f);
    CHECK(brakes.along == 2.f && brakes.speed == 0.f);
    CHECK(way::advance(ahead, {}, {0.f, 8.f}, 0.01f).speed == 2.f);
}

TEST(way_ahead, who_comes_too_fast_does_not_pass_the_end)
{
    // A new path that ends at once under a runner.
    const way::Ahead ahead = road({{0.1f, 4.5f}});
    way::State state{0.f, 4.5f};
    for (u32 frame = 0; frame < 60; ++frame)
    {
        state = way::advance(ahead, state, man, 1.f / 60.f);
        CHECK(state.along <= 0.1f && state.speed <= 4.5f);
    }
    CHECK(state.along == 0.1f && state.speed == 0.f);
    // A corner he cannot brake for: he comes into it too fast, and slows down there.
    const way::Ahead corner = road({{0.1f, 4.5f}, {3.f, 1.f}});
    const way::State inside = way::advance(corner, {0.f, 4.5f}, man, 0.05f);
    CHECK_NEAR(inside.speed, 4.5f - 0.05f * 8.f, 1e-3f);
    CHECK_NEAR(way::advance(corner, {0.f, 4.5f}, man, 0.6f).speed, 1.f, 1e-3f);
}

TEST(way_ahead, the_frames_do_not_matter)
{
    tests::Random random;
    for (u32 i = 0; i < 300; ++i)
    {
        way::Ahead ahead;
        const u32 count = 2 + random.below(way::Ahead::most_points - 1);
        for (u32 point = 0; point < count; ++point)
        {
            const float along = point ? ahead.points[point - 1].along + random(0.05f, 2.f) : 0.f;
            ahead.points[point] = {{along, 0.f, 0.f}, along, random(0.4f, 5.f)};
        }
        ahead.count = count;
        ahead.ends = random.below(2) != 0;
        const way::Pull pull{random.below(5) ? random(2.f, 12.f) : 0.f, random.below(5) ? random(2.f, 12.f) : 0.f};
        const way::State began{0.f, random(0.f, 4.f)};
        const u32 thirds = 1 + random.below(9); // of a second: whole frames of both
        const float seconds = float(thirds) / 3.f;
        const way::State slow = gone(ahead, began, pull, seconds, thirds * 5); // 15 a second
        const way::State fast = gone(ahead, began, pull, seconds, thirds * 48); // 144 a second
        CHECK_NEAR(slow.along, fast.along, 5e-3f, "way %u of %u points, %g s", i, count, seconds);
        CHECK_NEAR(slow.speed, fast.speed, 5e-2f, "way %u of %u points, %g s", i, count, seconds);
        // And every way that ends is gone to its end.
        if (ahead.ends)
        {
            const way::State end = gone(ahead, fast, pull, 120.f, 1200);
            CHECK(end.along == ahead.length() && end.speed == 0.f, "way %u: %g of %g m", i, end.along, ahead.length());
        }
    }
}

TEST(way_ahead, places_and_directions)
{
    way::Ahead ahead;
    ahead.points[0] = {{0.f, 0.f, 0.f}, 0.f, 2.f};
    ahead.points[1] = {{0.f, 0.f, 3.f}, 3.f, 2.f};
    ahead.points[2] = {{0.f, 0.f, 3.f}, 3.f, 2.f}; // the same point twice
    ahead.points[3] = {{4.f, 3.f, 3.f}, 8.f, 2.f}; // up a slope
    ahead.count = 4;
    CHECK(way::place_at(ahead, -1.f).similar({0.f, 0.f, 0.f}));
    CHECK(way::place_at(ahead, 1.5f).similar({0.f, 0.f, 1.5f}));
    CHECK(way::place_at(ahead, 3.f).similar({0.f, 0.f, 3.f}));
    CHECK(way::place_at(ahead, 5.5f).similar({2.f, 1.5f, 3.f}));
    CHECK(way::place_at(ahead, 99.f).similar({4.f, 3.f, 3.f}));
    CHECK(way::direction_at(ahead, 1.f).similar({0.f, 0.f, 1.f}));
    CHECK(way::direction_at(ahead, 3.f).similar({1.f, 0.f, 0.f}));
    CHECK(way::direction_at(ahead, 99.f).similar({1.f, 0.f, 0.f}));

    const way::Ahead nowhere{};
    CHECK(way::place_at(nowhere, 1.f).similar({0.f, 0.f, 0.f}) && way::direction_at(nowhere, 1.f).similar({0.f, 0.f, 0.f}));
    CHECK(way::advance(nowhere, {0.f, 2.f}, man, 0.1f).speed == 0.f);
    way::Ahead point;
    point.points[0] = {{1.f, 2.f, 3.f}, 0.f, 2.f};
    point.count = 1;
    CHECK(way::place_at(point, 7.f).similar({1.f, 2.f, 3.f}) && way::direction_at(point, 0.f).similar({0.f, 0.f, 0.f}));
}

TEST(way_ahead, a_way_that_goes_on_is_not_braked_for)
{
    const way::Ahead ahead = road({{3.f, 2.5f}}, false);
    const way::State there = way::advance(ahead, {0.f, 2.5f}, man, 5.f);
    CHECK(there.along == 3.f && there.speed == 2.5f);
    // What is known of the place behind the last point counts.
    way::Ahead slower = ahead;
    slower.points[slower.count - 1].most_speed = 1.f;
    CHECK_NEAR(way::advance(slower, {0.f, 2.5f}, man, 5.f).speed, 1.f, 1e-3f);
    // A place where nobody may go is not passed.
    const way::Ahead shut = road({{1.f, 2.f}, {1.f, 0.f}});
    const way::State stands = way::advance(shut, {}, man, 10.f);
    CHECK_NEAR(stands.along, 1.f, 1e-3f);
    CHECK_NEAR(stands.speed, 0.f, 1e-3f);
}
