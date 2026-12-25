// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The hands of the first-person view, without a player: how they come after the view.
#include "xrCore/xrCore.h"

#include "xrGame/item/da_hud_lag.h"

#include "check.h"

#include <cmath>

namespace
{
constexpr float speed = 5.f; // what a section has at the hip when it says nothing

Fvector looking(float heading) { return Fvector{std::sin(heading), 0.f, std::cos(heading)}; }

// How far the hands are behind after a turn that goes on for so many seconds and a rest that follows it.
Fvector behind(int rate, float turn, float turning, float resting)
{
    hud_lag lag;
    const float step = 1.f / float(rate);
    float heading = 0.f;
    Fvector last = lag.follow(looking(heading), speed, step);
    const int turns = int(std::lround(turning * float(rate))), rests = int(std::lround(resting * float(rate)));
    for (int i = 0; i < turns + rests; ++i)
    {
        if (i < turns)
            heading += turn * step;
        last = lag.follow(looking(heading), speed, step);
    }
    return last;
}
} // namespace

TEST(hands, the_hands_come_after_the_view_alike_at_any_rate)
{
    for (const float resting : {0.f, 0.1f, 0.5f})
    {
        const Fvector fine = behind(960, 2.f, 1.f, resting);
        CHECK(fine.magnitude() > 0.01f);
        for (const int rate : {30, 60, 240})
        {
            const float off = behind(rate, 2.f, 1.f, resting).distance_to(fine);
            CHECK(off < 0.001f, "at %d frames a second %g off after a rest of %g s", rate, off, resting);
        }
    }
    CHECK(behind(60, 2.f, 1.f, 4.f).magnitude() < 1e-4f);
}

TEST(hands, the_first_view_is_met_with_no_delay)
{
    hud_lag lag;
    CHECK(fis_zero(lag.follow(looking(1.f), speed, 0.016f).magnitude()));
    CHECK(lag.follow(looking(1.3f), speed, 0.016f).magnitude() > 0.1f);
    lag.forget();
    CHECK(fis_zero(lag.follow(looking(-2.f), speed, 0.016f).magnitude()));
    CHECK(fis_zero(lag.follow(looking(-2.f), speed, 0.016f).magnitude()));
}

TEST(hands, the_hands_look_no_farther_aside_than_at_a_right_angle)
{
    hud_lag lag;
    lag.follow(looking(0.f), speed, 0.016f);
    for (const float heading : {1.f, 2.f, 2.9f, 3.8f})
    {
        const Fvector view = looking(heading);
        Fvector look;
        look.sub(view, lag.follow(view, speed, 0.001f));
        CHECK(look.dotproduct(view) > -1e-3f, "%g ahead at %g", look.dotproduct(view), heading);
    }
    // A section may keep the hands from ever coming back.
    lag.forget();
    lag.follow(looking(0.f), 0.f, 0.016f);
    const float opened = lag.follow(looking(0.2f), 0.f, 0.016f).magnitude();
    CHECK_NEAR(lag.follow(looking(0.2f), 0.f, 1.f).magnitude(), opened, 1e-5f);
}
