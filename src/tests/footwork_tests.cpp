// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the legs of a person decide by the numbers of their clips: the way he goes by, the foot he starts with, the foot he
// stops on, a turn on the spot.
#include "xrCore/xrCore.h"

#include "creature/stalker_animation_gait.h"

#include "check.h"

using namespace MonsterSpace;

namespace
{
constexpr float degree = PI / 180.f;

// A walk of a second: the left foot comes down at 0.2, the right one at 0.7.
gait::Gait walk()
{
    gait::Gait made;
    made.kind = gait::Kind::Loop;
    made.loops = true;
    made.seconds = 1.f;
    made.velocity = {0.f, 0.f, 1.1f};
    made.feet.resize(2);
    made.feet[0].strikes = {0.2f};
    made.feet[1].strikes = {0.7f};
    return made;
}
} // namespace

TEST(footwork, the_body_faces_as_its_direction_says)
{
    // The way leads to the right of where he looks: he goes to the right, and his body is turned to the left of the way.
    CHECK(footwork::direction_by(90.f * degree, eMovementDirectionForward) == eMovementDirectionRight);
    CHECK(footwork::direction_by(-90.f * degree, eMovementDirectionForward) == eMovementDirectionLeft);
    CHECK(footwork::direction_by(180.f * degree, eMovementDirectionForward) == eMovementDirectionBackward);
    CHECK(footwork::direction_by(-179.f * degree, eMovementDirectionBackward) == eMovementDirectionBackward);
    CHECK(footwork::direction_by(3.f * degree, eMovementDirectionBackward) == eMovementDirectionForward);
    for (const footwork::Direction direction :
        {eMovementDirectionForward, eMovementDirectionBackward, eMovementDirectionLeft, eMovementDirectionRight})
    {
        // Turned so, he looks along the way he says he goes.
        const float offset = -footwork::body_turn(direction);
        CHECK(footwork::direction_by(offset, eMovementDirectionForward) == direction);
        CHECK(!footwork::is_across(offset, direction));
    }
}

TEST(footwork, a_direction_does_not_flicker)
{
    footwork::Direction now = eMovementDirectionForward;
    u32 changes = 0;
    // The aim trembles about the border of two directions.
    for (u32 i = 0; i < 200; ++i)
    {
        const float offset = (45.f + (i % 2 ? 8.f : -8.f)) * degree;
        const footwork::Direction next = footwork::direction_by(offset, now);
        changes += next != now;
        now = next;
    }
    CHECK(!changes);
    CHECK(footwork::direction_by(56.f * degree, eMovementDirectionForward) == eMovementDirectionRight);
    CHECK(footwork::direction_by(34.f * degree, eMovementDirectionRight) == eMovementDirectionForward);
    CHECK(footwork::is_across(81.f * degree, eMovementDirectionForward));
    CHECK(!footwork::is_across(79.f * degree, eMovementDirectionForward));
}

TEST(footwork, the_first_step_is_of_the_free_foot)
{
    const gait::Gait gait = walk();
    CHECK(footwork::last_foot(gait, 0.3f) == 0u);
    CHECK(footwork::last_foot(gait, 0.8f) == 1u);
    CHECK(footwork::last_foot(gait, 0.1f) == 1u); // over the seam
    CHECK(!footwork::last_foot(gait::Gait{}, 0.1f));

    const auto span = footwork::first_step(gait, 1);
    CHECK(span);
    if (span)
    {
        // The foot he stands on is down, the other one has not come down yet.
        CHECK(span->from < 0.7f && span->to > 0.7f && span->to < 1.2f);
    }
    CHECK(!footwork::first_step(gait::Gait{}, 0));
    CHECK(!footwork::first_step(gait, 5));
}

TEST(footwork, a_foot_comes_down_where_he_stops)
{
    // As fast as he goes until he has to brake, then evenly.
    CHECK_NEAR(footwork::seconds_to_stop(1.f, 2.f, 8.f), 0.375f + 0.25f, 1e-4f);
    CHECK_NEAR(footwork::seconds_to_stop(0.1f, 2.f, 8.f), 0.1f, 1e-4f);
    CHECK(footwork::seconds_to_stop(1.f, 0.f, 8.f) == 0.f);

    const gait::Gait gait = walk();
    for (float arrives = 0.45f; arrives < 1.2f; arrives += 0.05f)
    {
        for (float at = 0.f; at < 1.f; at += 0.1f)
        {
            const float rate = footwork::rate_to_land(gait, at, arrives, 1.f);
            CHECK(rate >= gait::g_pace->least_rate && rate <= gait::g_pace->most_rate);
            // Where the feet come down twice a second, one of them is never further off than the rate can help.
            if (rate > gait::g_pace->least_rate + 1e-3f && rate < gait::g_pace->most_rate - 1e-3f)
            {
                const float phase = std::fmod(at + arrives * rate, 1.f);
                CHECK(_abs(phase - 0.2f) < 1e-3f || _abs(phase - 0.7f) < 1e-3f);
            }
        }
    }
    CHECK(footwork::rate_to_land(gait, 0.1f, 0.05f, 1.1f) == 1.1f);
}

TEST(footwork, a_half_turn_takes_six_tenths_and_ends_there)
{
    for (const float frame : {1.f / 144.f, 1.f / 60.f, 1.f / 15.f})
    {
        float left = PI - 0.01f, speed = 0.f, passed = 0.f;
        while (left > 0.f && passed < 3.f)
        {
            speed = footwork::turn_speed(speed, left, {PI_MUL_2, 60.f}, frame);
            const float turned = _min(speed * frame, left);
            CHECK(turned >= 0.f);
            left -= turned;
            passed += frame;
        }
        CHECK(left <= 0.f);
        CHECK(passed < 0.75f);
    }
}

TEST(footwork, a_turn_keeps_its_side)
{
    using footwork::Side;
    CHECK(footwork::side_of_turn(10.f * degree, Side::None) == Side::None);
    CHECK(footwork::side_of_turn(40.f * degree, Side::None) == Side::Right);
    CHECK(footwork::side_of_turn(-40.f * degree, Side::None) == Side::Left);
    CHECK(footwork::side_of_turn(10.f * degree, Side::Right) == Side::Right);
    CHECK(footwork::side_of_turn(4.f * degree, Side::Right) == Side::None);
    CHECK(footwork::side_of_turn(-10.f * degree, Side::Right) == Side::None);

    // The aim has gone over his back: he turns on the way he has begun.
    CHECK_NEAR(footwork::keep_side(-175.f * degree, Side::Right), 185.f * degree, 1e-3f);
    CHECK_NEAR(footwork::keep_side(175.f * degree, Side::Left), -185.f * degree, 1e-3f);
    CHECK(footwork::keep_side(-90.f * degree, Side::Right) == -90.f * degree);
    CHECK(footwork::keep_side(-175.f * degree, Side::None) == -175.f * degree);
}

TEST(footwork, a_clip_turns_the_body_as_it_turns_itself)
{
    gait::Gait turn;
    turn.kind = gait::Kind::Turn;
    turn.seconds = 1.f;
    turn.spin = -1.5f;
    CHECK_NEAR(footwork::turn_of_clip(turn, 0.5f), 1.5f, 1e-4f);

    // It turns in its second half alone.
    turn.travels = true;
    turn.spin = 1.f;
    for (u32 frame = 0; frame <= 30; ++frame)
        turn.way.push_back({{}, frame > 15 ? float(frame - 15) / 15.f : 0.f, 0.f});
    CHECK_NEAR(footwork::turn_of_clip(turn, 0.1f), 0.5f, 1e-3f);
    CHECK_NEAR(footwork::turn_of_clip(turn, 0.7f), 2.f, 1e-2f);
}
