// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Bodies on walls and ceilings: their headings there (BodyLevel.h) and their leaps from one surface to another (Leap.h).
#include "xrCore/xrCore.h"

#include "check.h"

#include "Common/world/BodyLevel.h"
#include "xrNav/Leap.h"

#include <initializer_list>

namespace
{
constexpr float Gravity = 9.81f;
constexpr Fvector Up{0.f, 1.f, 0.f}, Down{0.f, -1.f, 0.f}, Right{1.f, 0.f, 0.f}, Left{-1.f, 0.f, 0.f}, Ahead{0.f, 0.f, 1.f},
    Back{0.f, 0.f, -1.f};

Fvector unit(tests::Random& random)
{
    Fvector result;
    do
        result.set(random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f));
    while (result.square_magnitude() < .01f || result.square_magnitude() > 1.f);
    return result.normalize();
}

// What a body with a heading has when it has gone over surfaces with these "up", evenly from each to the next.
float heading_over(std::initializer_list<Fvector> ups)
{
    constexpr int steps = 12;
    float heading = 0.f;
    Fvector up = *ups.begin();
    for (const Fvector& next : ups)
    {
        const Fvector begin = up;
        for (int step = 1; step <= steps; ++step)
        {
            const Fvector now = Fvector().lerp(begin, next, float(step) / steps).normalize();
            heading += BodyLevel::turned(up, now);
            up = now;
        }
    }
    return angle_normalize_signed(heading);
}
} // namespace

TEST(climb, the_level_of_a_surface)
{
    tests::Random random;
    for (int round = 0; round < 200; ++round)
    {
        const Fvector up = unit(random), direction = unit(random);
        const Fmatrix level = BodyLevel::axes(up);
        CHECK(level.j.similar(up, 1e-5f));
        CHECK_NEAR(level.i.dotproduct(level.j), 0.f, 1e-4f);
        CHECK_NEAR(level.i.magnitude(), 1.f, 1e-4f);
        CHECK(Fvector().crossproduct(level.i, level.j).similar(level.k, 1e-4f));
        CHECK(BodyLevel::to_level(up, up).similar(Up, 1e-4f));
        CHECK(BodyLevel::from_level(up, BodyLevel::to_level(up, direction)).similar(direction, 1e-4f));
    }
    // On the ground the world is what it is.
    const Fvector direction{.3f, -.5f, .8f};
    CHECK(BodyLevel::to_level(Up, direction).similar(direction, 1e-6f));
}

TEST(climb, a_heading_goes_with_the_body)
{
    // Over the floor, a wall, the ceiling, the wall across and down again: ahead is where it was.
    CHECK_NEAR(heading_over({Up, Back, Down, Ahead, Up}), 0.f, .01f);
    CHECK_NEAR(heading_over({Up, Right, Down, Left, Up}), 0.f, .01f);
    CHECK_NEAR(heading_over({Up, Right, Up}), 0.f, .01f);
    // Round a corner of a box it is turned by a right angle, one way or the other.
    CHECK_NEAR(std::fabs(heading_over({Up, Right, Ahead, Up})), PI_DIV_2, .01f);
    CHECK_NEAR(heading_over({Up, Right, Ahead, Up}), -heading_over({Up, Ahead, Right, Up}), .01f);

    // On any way the direction in the world is the one that was carried along.
    tests::Random random;
    Fvector up = Up, direction = Ahead;
    float heading = direction.getH();
    for (int step = 0; step < 300; ++step)
    {
        const Fvector next = Fvector().mad(up, unit(random), .2f).normalize();
        heading += BodyLevel::turned(up, next);
        direction = BodyLevel::carried(up, next, direction).normalize();
        up = next;
        CHECK_NEAR(direction.dotproduct(up), 0.f, 1e-3f);
        CHECK(BodyLevel::from_level(up, Fvector().setHP(heading, 0.f)).similar(direction, .01f), "step %d", step);
    }
}

TEST(climb, the_least_leap)
{
    using Nav::Leap;

    // Straight down from a ceiling it only lets go.
    const std::optional<Leap> drop = Leap::least({{0.f, 3.f, 0.f}, Down}, {{0.f, 0.f, 0.f}, Up}, Gravity);
    CHECK(drop);
    if (drop)
    {
        CHECK_NEAR(drop->duration(), std::sqrt(6.f / Gravity), .001f);
        CHECK_NEAR(drop->velocity(0.f).magnitude(), 0.f, .01f);
    }
    // Never up into the ceiling it hangs from.
    const std::optional<Leap> aside = Leap::least({{0.f, 3.f, 0.f}, Down}, {{4.f, 0.f, 0.f}, Up}, Gravity);
    CHECK(aside);
    if (aside)
        CHECK(aside->velocity(0.f).y < .01f);
    // From wall to wall.
    const std::optional<Leap> across = Leap::least({{0.f, 2.f, 0.f}, Right}, {{3.f, 2.f, 0.f}, Left}, Gravity);
    CHECK(across);
    if (across)
    {
        CHECK_NEAR(across->duration(), std::sqrt(6.f / Gravity), .001f);
        CHECK(across->at(across->duration()).similar({3.f, 2.f, 0.f}, .001f));
        CHECK(across->hastened(2.f).at(across->duration() / 2.f).similar({3.f, 2.f, 0.f}, .001f));
    }
    // Onto a wall that looks away, and onto a ceiling that is lower than the feet.
    CHECK(!Leap::least({{0.f, 0.f, 0.f}, Up}, {{3.f, 0.f, 0.f}, Right}, Gravity));
    CHECK(!Leap::least({{0.f, 3.f, 0.f}, Up}, {{3.f, 0.f, 0.f}, Down}, Gravity));

    tests::Random random;
    int leaps = 0;
    for (int round = 0; round < 500; ++round)
    {
        const Nav::SurfacePlace from{unit(random) * random(0.f, 5.f), unit(random)};
        const Nav::SurfacePlace to{unit(random) * random(0.f, 5.f), unit(random)};
        const std::optional<Leap> leap = Leap::least(from, to, Gravity);
        if (!leap)
            continue;
        ++leaps;
        const float time = leap->duration();
        CHECK(leap->at(0.f).similar(from.position, .001f));
        CHECK(leap->at(time).similar(to.position, .01f));
        CHECK(leap->velocity(0.f).dotproduct(from.up) > -.01f);
        CHECK(leap->velocity(time).dotproduct(to.up) < .01f);
    }
    CHECK(leaps > 50, "%d", leaps);
}

TEST(climb, up_turns_evenly_in_a_leap)
{
    for (const Fvector& to : {Up, Right, Down, Back})
    {
        const Nav::Leap leap({{0.f, 3.f, 0.f}, Down}, {{2.f, 0.f, 1.f}, to}, Gravity, 1.f);
        const float whole = std::acos(clampr(Down.dotproduct(to), -1.f, 1.f));
        for (int step = 0; step <= 10; ++step)
        {
            const Fvector up = leap.up(step * .1f);
            CHECK_NEAR(up.magnitude(), 1.f, 1e-4f);
            CHECK_NEAR(std::acos(clampr(up.dotproduct(Down), -1.f, 1.f)), whole * step * .1f, .01f, "step %d", step);
        }
        CHECK(leap.up(1.f).similar(to, .001f));
        CHECK(leap.up(7.f).similar(to, .001f));
    }
}
