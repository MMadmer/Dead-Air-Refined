// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Bodies in the world (xrGame/presence.h): how fast one goes from two places of it, and what the wind does to it. And what the
// hands on the gamepad feel of the hits it takes (xrGame/player/HitRumble.h).
#include "xrCore/xrCore.h"

#include "xrGame/player/HitRumble.h"
#include "xrGame/presence.h"

#include "check.h"

TEST(presence, a_body_that_was_put_somewhere_has_no_speed)
{
    const Fvector from{1.f, 2.f, 3.f};
    const Fvector walk = presence::velocity_of(from, {1.03f, 2.f, 3.04f}, 0.01f, 15.f);
    CHECK_NEAR(walk.x, 3.f, 1e-3f);
    CHECK_NEAR(walk.z, 4.f, 1e-3f);

    // The fall is no part of the way over the ground.
    CHECK_NEAR(presence::velocity_of(from, {1.f, 1.7f, 3.f}, 0.01f, 15.f).y, -30.f, 1e-2f);
    CHECK(presence::velocity_of(from, {1.2f, 2.f, 3.f}, 0.01f, 15.f).square_magnitude() == 0.f);
    CHECK_NEAR(presence::velocity_of(from, {1.2f, 2.f, 3.f}, 0.01f, 60.f).x, 20.f, 1e-2f);
    CHECK(presence::velocity_of(from, {1.f, 9.f, 3.f}, 0.01f, 60.f).square_magnitude() == 0.f);
    CHECK(presence::velocity_of(from, {1.1f, 2.f, 3.f}, 0.f, 15.f).square_magnitude() == 0.f);
}

TEST(presence, only_a_strong_wind_pushes_and_a_wall_takes_the_most_of_it)
{
    const Fvector gale{0.f, 0.f, 11.f};
    CHECK_NEAR(presence::drag(gale, 1.f).z, 0.46f * 121.f, 1e-3f);
    CHECK(presence::drag({0.f, 0.f, 4.f}, 1.f).square_magnitude() == 0.f);
    CHECK(presence::drag(gale, 0.35f).square_magnitude() == 0.f);
    CHECK_NEAR(presence::drag({20.f, 0.f, 0.f}, 0.35f).x, 0.46f * 49.f, 1e-3f);
    CHECK(presence::drag(gale, 0.f).square_magnitude() == 0.f);
}

TEST(rumble, the_hands_feel_what_the_released_game_gave_them)
{
    const PadShake bullet = shake_of(ALife::eHitTypeFireWound, 0.4f, 0.5f, 0.3f);
    CHECK_NEAR(bullet.light, 4.f, 1e-6f);
    CHECK_NEAR(bullet.heavy, 0.1f, 1e-6f);
    CHECK(bullet.seconds == 0.3f);
    CHECK_NEAR(shake_of(ALife::eHitTypeStrike, 0.4f, 90.f, 0.2f).heavy, 0.1f, 1e-6f);
    CHECK_NEAR(shake_of(ALife::eHitTypeStrike, 0.4f, 0.05f, 0.2f).heavy, 0.05f, 1e-6f);
    // Without a push the heavy motor goes with the light one, but for what does not strike.
    CHECK_NEAR(shake_of(ALife::eHitTypeStrike, 0.005f, 0.f, 0.2f).heavy, 0.5f, 1e-6f);
    CHECK(shake_of(ALife::eHitTypeRadiation, 0.4f, 0.5f, 0.2f).heavy == 0.f);
    CHECK(shake_of(ALife::eHitTypeBurn, 0.005f, 0.5f, 0.2f).heavy == 0.f);
    CHECK_NEAR(shake_of(ALife::eHitTypeBurn, 0.05f, 0.5f, 0.2f).heavy, 0.1f, 1e-6f);
}

TEST(rumble, a_blast_shakes_on_and_dies_away)
{
    BlastRumble rumble;
    CHECK(!rumble.next(0.f));

    const PadShake first = rumble.begin({.heavy = 0.1f, .light = 10.f, .seconds = 2.f}, 5.f);
    CHECK(first.heavy == 0.1f && first.light == 10.f && first.seconds == BlastRumble::stroke);
    CHECK(!rumble.next(5.1f));

    float now = 5.25f, before = 1.f;
    int strokes = 0;
    for (; now < 6.99f; now += 0.25f, ++strokes)
    {
        const auto shake = rumble.next(now);
        CHECK(shake && shake->heavy == 0.f, "stroke %d", strokes);
        if (!shake)
            return;
        CHECK_NEAR(shake->light, 1.f - (now - 5.f) / 2.f, 1e-3f);
        CHECK(shake->light < before && shake->seconds > BlastRumble::every, "stroke %d", strokes);
        CHECK(!rumble.next(now + 0.1f), "stroke %d", strokes);
        before = shake->light;
    }
    CHECK(strokes == 7, "%d strokes", strokes);
    CHECK(!rumble.next(now) && !rumble.next(now + 10.f));

    // One shorter than a stroke is over with it.
    CHECK(rumble.begin({.light = 1.f, .seconds = 0.2f}, 20.f).seconds == 0.2f);
    CHECK(!rumble.next(20.3f));
}
