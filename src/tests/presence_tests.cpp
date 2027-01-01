// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Bodies in the world (xrGame/object/presence.h): how fast one goes from two places of it, and what the wind does to it. And what the
// hands on the gamepad feel of the hits it takes (xrGame/player/HitRumble.h).
#include "xrCore/xrCore.h"

#include "xrGame/player/HitRumble.h"
#include "xrGame/object/presence.h"
#include "xrEngine/device.h"
#include "xrEngine/env/Wind.h"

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

TEST(presence, only_a_strong_wind_pushes)
{
    CHECK_NEAR(presence::drag({0.f, 0.f, 11.f}).z, 0.46f * 121.f, 1e-3f);
    CHECK_NEAR(presence::drag({-7.f, 0.f, 0.f}).x, -0.46f * 49.f, 1e-3f);
    CHECK(presence::drag({0.f, 0.f, 4.f}).square_magnitude() == 0.f);
    CHECK(presence::drag({}).square_magnitude() == 0.f);
}

// Where nobody asks for the wind at a place there is none that would push.
TEST(presence, a_body_the_air_may_not_push_is_not_pushed)
{
    constexpr float chest = 1.2f;
    env::WindFrame wind = env::StillAir();
    CHECK(!presence::may_push(wind, {}));

    int calm = 0, windy = 0;
    for (wind.norm = 0.f; wind.norm <= 1.25f; wind.norm += 0.05f)
    {
        for (const float surge : {0.f, 0.3f, 1.f})
        {
            wind.surge.set(0.f, 0.f, surge);
            const float most = wind.StrongestBreeze(chest);
            for (int i = 0; i < 200; ++i)
            {
                wind.dir = float(i) * 0.37f;
                wind.field_ofs.set(float(i) * 3.1f, float(i) * 1.7f);
                const Fvector place{float(i % 20) * 7.3f - 60.f, 0.f, float(i / 20) * 11.9f - 50.f};
                const Fvector breeze = wind.BreezeAt(place, chest);
                CHECK(breeze.magnitude() <= most + 1e-3f, "%f over %f", breeze.magnitude(), most);
                const bool may = presence::may_push(wind, place);
                CHECK(may || presence::drag(breeze).square_magnitude() == 0.f);
                ++(may ? windy : calm);
            }
        }
    }
    CHECK(calm && windy);
}

TEST(presence, a_blast_pushes_in_a_calm)
{
    env::WindSource source;
    source.shape = env::WindSource::Shape::blast;
    source.pos.set(10.f, 1.f, 10.f);
    source.radius = 8.f;
    source.hold = 1.f;
    env::WindSources sources;
    Device.fTimeGlobal = 50.f;
    sources.Submit(source);
    env::WindFrame wind = env::StillAir();
    sources.Pack(50.2f, {0.f, 0.f, 0.f}, wind.sources);
    CHECK(presence::may_push(wind, {14.4f, 1.f, 10.f}));
    CHECK(!presence::may_push(wind, {40.f, 1.f, 10.f}));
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
    CHECK(shake_of(ALife::eHitTypeBurn, 0.005f, 0.5f, 0.2f).heavy == 0.f);
    CHECK_NEAR(shake_of(ALife::eHitTypeBurn, 0.05f, 0.5f, 0.2f).heavy, 0.1f, 1e-6f);
}

TEST(rumble, a_dose_is_a_faint_tick_however_strong)
{
    for (const float damage : {0.0005f, 0.02f, 1.f})
    {
        const PadShake dose = shake_of(ALife::eHitTypeRadiation, damage, 0.5f, 3.f);
        CHECK(dose.heavy == 0.f && dose.light > 0.f && dose.light < 0.1f && dose.seconds < 0.2f);
    }
}

TEST(rumble, a_blast_shakes_on_and_dies_away)
{
    BlastRumble rumble;
    CHECK(!rumble.next(0.f));

    const PadShake first = rumble.begin({.heavy = 0.1f, .light = 10.f, .seconds = 2.f}, 5.f);
    CHECK(first.heavy == 0.1f && first.light == 10.f && first.seconds == 0.3f);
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
        CHECK(shake->light < before && shake->seconds > 0.2f, "stroke %d", strokes);
        CHECK(!rumble.next(now + 0.1f), "stroke %d", strokes);
        before = shake->light;
    }
    CHECK(strokes == 7, "%d strokes", strokes);
    CHECK(!rumble.next(now) && !rumble.next(now + 10.f));

    // One shorter than a stroke is over with it.
    CHECK(rumble.begin({.light = 1.f, .seconds = 0.2f}, 20.f).seconds == 0.2f);
    CHECK(!rumble.next(20.3f));
}
