// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How those who fly, crawl and drive pass each other (xrNav/Avoidance.h): nobody touches anybody, and everybody comes to
// where it goes.
#include "xrCore/xrCore.h"

#include "check.h"

#include "xrNav/Avoidance.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
using Nav::Avoidance, Nav::Traveller;

struct Crowd
{
    std::vector<Traveller> bodies;
    std::vector<Fvector> goals;
    float speed;
    float horizon;
    const Fvector* up;

    float nearest{flt_max}; // between two of them, less their radii
    u32 steps{};

    void add(const Fvector& from, const Fvector& to, const float radius, const bool yields = true)
    {
        bodies.push_back({from, Fvector().sub(to, from).normalize().mul(speed), radius, yields});
        goals.push_back(to);
    }

    // Until everybody is there; who is there is gone.
    bool go(const u32 most)
    {
        constexpr float dt = .05f;
        std::vector<char> there(bodies.size());
        for (steps = 0; steps < most; ++steps)
        {
            const std::vector<Traveller> before = bodies;
            for (size_t i = 0; i < bodies.size(); ++i)
            {
                const float left = before[i].position.distance_to(goals[i]);
                there[i] |= left < 1.f;
                if (there[i])
                    continue;
                Avoidance avoidance(before[i], horizon, speed, up);
                for (size_t k = 0; k < bodies.size(); ++k)
                    if (k != i && !there[k])
                        avoidance.mind(before[k]);
                const Fvector wanted = Fvector().sub(goals[i], before[i].position).mul(speed / left);
                bodies[i].velocity = before[i].yields ? avoidance.velocity(wanted) : wanted;
                CHECK(bodies[i].velocity.magnitude() < speed * 1.001f, "%f", bodies[i].velocity.magnitude());
                if (up)
                    CHECK_NEAR(bodies[i].velocity.dotproduct(*up), 0.f, 1e-3f);
                bodies[i].position.mad(bodies[i].velocity, dt);
            }
            for (size_t i = 0; i < bodies.size(); ++i)
                for (size_t k = 0; k < i; ++k)
                    if (!there[i] && !there[k] && (bodies[i].yields || bodies[k].yields))
                        nearest = std::min(nearest, bodies[i].position.distance_to(bodies[k].position) - bodies[i].radius - bodies[k].radius);
            if (std::ranges::all_of(there, [](const char is) { return is != 0; }))
                return true;
        }
        return false;
    }
};

// Everybody to the opposite side of a circle in the plane across `up`.
void cross_circle(Crowd& crowd, const u32 count, const Fvector& up, const float radius, const float body)
{
    Fvector one = Fvector().crossproduct(up, std::abs(up.x) < .9f ? Fvector{1.f, 0.f, 0.f} : Fvector{0.f, 0.f, 1.f});
    one.normalize();
    const Fvector two = Fvector().crossproduct(up, one);
    for (u32 i = 0; i < count; ++i)
    {
        const float angle = PI_MUL_2 * float(i) / float(count);
        const Fvector from = Fvector().mul(one, radius * std::cos(angle)).mad(two, radius * std::sin(angle));
        crowd.add(from, Fvector().mul(from, -1.f), body);
    }
}
} // namespace

TEST(nav_avoidance, crawlers_cross_on_a_floor_and_on_a_wall)
{
    for (const Fvector& up : {Fvector{0.f, 1.f, 0.f}, Fvector{1.f, 0.f, 0.f}, Fvector{.6f, 0.f, -.8f}})
        for (const u32 count : {2u, 3u, 4u, 8u, 12u})
        {
            Crowd crowd{.speed = 3.f, .horizon = 2.f, .up = &up};
            cross_circle(crowd, count, up, 12.f, .6f);
            CHECK(crowd.go(400), "%u of them, %u steps", count, crowd.steps);
            CHECK(crowd.nearest > -.03f, "%u of them come as near as %f", count, crowd.nearest);
        }
}

TEST(nav_avoidance, flyers_cross_in_the_air)
{
    for (const u32 count : {2u, 5u, 12u})
    {
        Crowd crowd{.speed = 10.f, .horizon = 4.f, .up = nullptr};
        cross_circle(crowd, count, {0.f, 1.f, 0.f}, 40.f, 2.f);
        CHECK(crowd.go(300), "%u of them, %u steps", count, crowd.steps);
        CHECK(crowd.nearest > -.05f, "%u of them come as near as %f", count, crowd.nearest);
    }
    // One above the other.
    Crowd crowd{.speed = 10.f, .horizon = 4.f, .up = nullptr};
    crowd.add({0.f, -40.f, 0.f}, {0.f, 40.f, 0.f}, 2.f);
    crowd.add({0.f, 40.f, 0.f}, {0.f, -40.f, 0.f}, 2.f);
    CHECK(crowd.go(300) && crowd.nearest > -.05f, "%u steps, %f", crowd.steps, crowd.nearest);
}

TEST(nav_avoidance, who_does_not_yield_is_passed)
{
    const Fvector up{0.f, 1.f, 0.f};
    Crowd crowd{.speed = 4.f, .horizon = 3.f, .up = &up};
    crowd.add({-20.f, 0.f, 0.f}, {20.f, 0.f, 0.f}, 1.f);
    crowd.add({20.f, 0.f, 0.f}, {-20.f, 0.f, 0.f}, 2.f, false);
    crowd.add({0.f, 0.f, -18.f}, {0.f, 0.f, 18.f}, 2.f, false);
    CHECK(crowd.go(500) && crowd.nearest > -.1f, "%u steps, %f", crowd.steps, crowd.nearest);
}

TEST(nav_avoidance, many_at_random_places_come_to_theirs)
{
    const Fvector up{0.f, 1.f, 0.f};
    tests::Random random{61};
    for (u32 round = 0; round < 6; ++round)
    {
        Crowd crowd{.speed = 3.f, .horizon = 2.f, .up = &up};
        for (u32 tries = 0; tries < 200 && crowd.bodies.size() < 20; ++tries)
        {
            const Fvector from{random(-18.f, 18.f), 0.f, random(-18.f, 18.f)}, to{random(-18.f, 18.f), 0.f, random(-18.f, 18.f)};
            if (from.distance_to(to) > 5.f &&
                std::ranges::none_of(crowd.bodies, [&](const Traveller& other) { return other.position.distance_to(from) < 2.f; }))
                crowd.add(from, to, .5f);
        }
        CHECK(crowd.go(800), "round %u", round);
        CHECK(crowd.nearest > -.1f, "round %u: %f", round, crowd.nearest);
    }
}

TEST(nav_avoidance, the_order_the_others_are_told_in_does_not_matter)
{
    tests::Random random{63};
    const auto way = [&] { return Fvector{random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f)}.normalize_safe(); };
    constexpr float speed = 5.f;
    u32 apart = 0;
    for (u32 i = 0; i < 300; ++i)
    {
        const Traveller self{{0.f, 0.f, 0.f}, way().mul(speed), .5f};
        std::vector<Traveller> others(1 + i % 16);
        for (Traveller& other : others)
            other = {way().mul(random(2.f, 12.f)), way().mul(random(0.f, 6.f)), random(.3f, 1.f), i % 2 == 0};
        const Fvector wanted = way().mul(speed);
        Fvector velocity[2];
        for (Fvector& result : velocity)
        {
            Avoidance avoidance(self, 3.f, speed);
            for (const Traveller& other : others)
                avoidance.mind(other);
            result = avoidance.velocity(wanted);
            std::ranges::reverse(others);
        }
        apart += velocity[0].distance_to(velocity[1]) > .02f * speed;
    }
    // On the verge of taking another way round a last bit decides.
    CHECK(apart < 6, "%u of 300", apart);
}

TEST(nav_avoidance, nobody_goes_faster_than_a_wall_allows)
{
    tests::Random random{62};
    const auto way = [&] { return Fvector{random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f)}.normalize_safe(); };
    for (u32 i = 0; i < 300; ++i)
    {
        const float speed = random(1.f, 12.f);
        const Traveller self{{0.f, 0.f, 0.f}, way().mul(speed), random(.3f, 2.f)};
        Avoidance avoidance(self, 3.f, speed);
        const Fvector walls[]{way(), way(), way()};
        for (const Fvector& wall : walls)
            avoidance.hold_back(wall, speed * .2f);
        // So many that not all of them can be passed.
        for (u32 k = 0; k < i % 24; ++k)
            avoidance.mind({way().mul(random(0.f, 8.f)), way().mul(random(0.f, 10.f)), random(.3f, 2.f), k % 2 == 0});
        const Fvector velocity = avoidance.velocity(way().mul(speed));
        CHECK(velocity.magnitude() < speed * 1.001f, "%f of %f", velocity.magnitude(), speed);
        for (const Fvector& wall : walls)
            CHECK(velocity.dotproduct(wall) < speed * .2f + .01f, "%f of %f", velocity.dotproduct(wall), speed * .2f);
    }
}
