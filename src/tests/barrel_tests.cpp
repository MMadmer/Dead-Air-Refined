// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The barrel of a person's weapon: how it is brought to the point he aims at and when what he holds may leave his hands.
#include "xrCore/xrCore.h"
#include "xrGame/creature/barrel.h"

#include "check.h"

#include <algorithm>

namespace
{
using namespace barrel;

Fvector towards(const float heading, const float pitch) { return Fvector().setHP(heading, pitch); }
} // namespace

TEST(barrel, the_way_goes_round_the_short_side)
{
    const Angles near_way = way(towards(.1f, 0.f), towards(.3f, .2f));
    CHECK_NEAR(near_way.heading, .2f, 1e-4f);
    CHECK_NEAR(near_way.pitch, .2f, 1e-4f);
    CHECK_NEAR(way(towards(PI - .1f, 0.f), towards(-PI + .1f, 0.f)).heading, .2f, 1e-3f);
}

TEST(barrel, a_round_is_brought_no_further_than_the_hands_reach)
{
    const Fvector along = towards(.4f, -.1f);
    const Fvector close = towards(.4f + g_hold->still_reach * .5f, -.1f);
    CHECK_NEAR(between(brought(along, close, g_hold->still_reach), close), 0.f, 1e-3f);

    const Fvector aside = towards(1.f, .2f);
    const Fvector made = brought(along, aside, g_hold->still_reach);
    CHECK_NEAR(between(along, made), g_hold->still_reach, 1e-3f);
    CHECK_NEAR(between(made, aside), between(along, aside) - g_hold->still_reach, 1e-3f);

    // Behind him there is no way to turn to.
    CHECK_NEAR(between(brought(along, Fvector(along).invert(), g_hold->last_reach), along), 0.f, 1e-3f);
}

TEST(barrel, what_is_nearer_than_the_muzzle_is_met_from_behind_it)
{
    const Fvector grip{0.f, 1.5f, 0.f}, muzzle{0.f, 1.5f, .8f}, along{0.f, 0.f, 1.f};
    CHECK_NEAR(origin(muzzle, grip, along, {0.f, 1.5f, 30.f}).z, .8f, 1e-4f);
    CHECK_NEAR(origin(muzzle, grip, along, {0.f, 1.5f, 1.f}).z, .4f, 1e-4f);
    CHECK_NEAR(origin(muzzle, grip, along, {0.f, 1.5f, .1f}).z, 0.f, 1e-4f);
}

// The pose that answers a turn is seen a frame later.
TEST(barrel, the_body_brings_the_barrel_to_the_point_and_rests)
{
    for (const float rate : {20.f, 60.f, 144.f})
    {
        const Angles clip{7.f * degree, -6.f * degree};
        Laying laying;
        Angles shown{};
        float furthest = 0.f;
        const float seconds = 1.f / rate;
        for (float time = 0.f; time < 1.f; time += seconds)
        {
            const Angles error{-clip.heading - shown.heading, -clip.pitch - shown.pitch};
            laying.follow(error, seconds);
            shown = laying.turn();
            furthest = std::max(furthest, std::abs(shown.heading));
        }
        CHECK_NEAR(shown.heading, -clip.heading, .1f * degree, "%.0f frames", rate);
        CHECK_NEAR(shown.pitch, -clip.pitch, .1f * degree, "%.0f frames", rate);
        CHECK(furthest <= clip.heading + .1f * degree);

        for (float time = 0.f; time < 2.f; time += seconds)
            laying.relax(seconds);
        CHECK_NEAR(laying.turn().heading, 0.f, .1f * degree, "%.0f frames", rate);
    }
}

TEST(barrel, the_body_does_not_break_its_back_for_the_barrel)
{
    Laying laying;
    for (int frame = 0; frame < 300; ++frame)
        laying.follow({30.f * degree, 0.f}, .016f);
    CHECK_NEAR(laying.turn().heading, g_hold->most_laid, 1e-4f);

    // A weapon that hangs down is not held to aim.
    laying.reset();
    for (int frame = 0; frame < 300; ++frame)
        laying.follow({0.f, 50.f * degree}, .016f);
    CHECK_NEAR(laying.turn().pitch, 0.f, 1e-6f);
}

TEST(barrel, an_aim_in_vain_ends)
{
    Patience patience;
    const auto wait = [&](const float seconds, const bool settled, const bool held) {
        for (float time = 0.f; time < seconds; time += .01f)
            patience.count(settled, held, .01f);
    };
    wait(.9f, false, false);
    CHECK(!patience.lost());
    CHECK_NEAR(patience.reach(g_hold->still_reach), g_hold->still_reach, 1e-6f);
    wait(1.f, false, false);
    CHECK(patience.lost() && !patience.over());
    CHECK(patience.reach(g_hold->still_reach) > g_hold->still_reach &&
        patience.reach(g_hold->still_reach) < g_hold->last_reach);

    // What it has come to is kept while it is enough, and forgotten when nothing of it is needed.
    const float reach = patience.reach(g_hold->still_reach);
    wait(5.f, false, true);
    CHECK_NEAR(patience.reach(g_hold->still_reach), reach, 1e-6f);
    wait(2.f, false, false);
    CHECK(patience.over());
    CHECK_NEAR(patience.reach(g_hold->moving_reach), g_hold->last_reach, 1e-6f);
    wait(.02f, true, true);
    CHECK(!patience.lost());
}

TEST(barrel, a_blow_takes_the_hold_of_the_weapon_for_a_while)
{
    Shake shake;
    CHECK(shake.share() == 0.f);
    shake.struck(.5f);
    CHECK_NEAR(shake.share(), .5f, 1e-6f);
    shake.struck(.5f);
    CHECK_NEAR(shake.share(), .75f, 1e-6f, "blows that come together add up");
    shake.struck(5.f);
    CHECK_NEAR(shake.share(), 1.f, 1e-6f);

    float before = shake.share(), lasted = 0.f;
    while (shake.share() > 0.f && lasted < 3.f)
    {
        shake.pass(1.f / 60.f);
        CHECK(shake.share() <= before);
        before = shake.share();
        lasted += 1.f / 60.f;
    }
    CHECK(lasted > 1.f && lasted < 1.4f, "he has it again after %g s", lasted);

    // With nothing of the hold left the round goes along the barrel.
    const Fvector along{0.f, 0.f, 1.f}, wanted = Fvector().setHP(6.f * degree, 0.f);
    CHECK_NEAR(between(brought(along, wanted, 0.f), along), 0.f, 1e-3f);
}

TEST(barrel, nobody_looks_through_his_back)
{
    // What the bones can do they do in full.
    const Bend ahead = bend({.6f, -.3f}, 1.f, 0.f, {}, {});
    CHECK_NEAR(ahead.chest.heading, .6f, 1e-5f);
    CHECK_NEAR(ahead.chest.pitch, -.3f, 1e-5f);
    CHECK_NEAR(ahead.neck.heading, 0.f, 1e-5f);

    for (float heading = -PI; heading <= PI; heading += .05f)
    {
        const Bend bent = bend({over_shoulder(heading, heading), 0.f}, 1.f, 0.f, {g_hold->most_laid, 0.f}, {.5f, 0.f});
        CHECK(std::abs(bent.chest.heading) <= g_hold->most_chest + 1e-4f, "%.2f", heading);
        CHECK(std::abs(bent.neck.heading) <= g_hold->most_neck + 1e-4f, "%.2f", heading);
    }
    // Over the shoulder he has begun with.
    CHECK(over_shoulder(PI - .1f, -2.f) < 0.f);
    CHECK(over_shoulder(-PI + .1f, 2.f) > 0.f);
    CHECK(over_shoulder(1.f, -2.f) > 0.f);
}

TEST(barrel, the_hand_lets_go_at_its_fastest)
{
    // Forward and to a stop, at 7 metres a second when half a second is over.
    const auto ahead = [](const float time) {
        const float x = (time - .5f) / .08f;
        return -.3f + 7.f * .08f * std::sqrt(PI) * .5f * (1.f + std::erf(x));
    };
    for (const float rate : {30.f, 60.f, 144.f})
    {
        Swing swing;
        float left = 0.f;
        for (float time = 0.f; time < 1.f && left == 0.f; time += 1.f / rate)
            if (swing.passes(ahead(time), 1.f / rate))
                left = time;
        CHECK(left > .5f && left < .6f, "at %.3f, %.0f frames", left, rate);
    }

    // A hand that only sways holds on.
    Swing swing;
    for (float time = 0.f; time < 3.f; time += .016f)
        CHECK(!swing.passes(.2f * std::sin(time * 6.f), .016f));
}
