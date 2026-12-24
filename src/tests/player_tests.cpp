// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The command of a player (xrGame/player/PlayerCommand.h): what held and tapped keys, a stick and the settings make of it, the
// same for every device.

#include "xrCore/xrCore.h"

#include "xrGame/actor_defs.h"
#include "xrGame/player/PlayerCommand.h"

#include "check.h"

using namespace ACTOR_DEFS;

namespace
{
ControllerAxisState pushed(float x, float y)
{
    ControllerAxisState stick{};
    stick.x = x;
    stick.y = y;
    stick.magnitude = _sqrt(x * x + y * y);
    return stick;
}
} // namespace

TEST(player, a_held_key_walks_and_a_released_one_does_not)
{
    PlayerCommand command;
    command.Press(kFWD);
    command.Hold(kFWD);
    CHECK(command.BodyWish(0, false) == mcFwd);
    command.Answered();
    command.Hold(kFWD);
    CHECK(command.BodyWish(0, false) == mcFwd);
    command.Release(kFWD);
    command.Answered();
    CHECK(command.BodyWish(0, false) == 0);
}

TEST(player, a_tap_between_two_updates_is_not_lost)
{
    PlayerCommand command;
    for (const EGameActions action : { kFWD, kJUMP, kL_LOOKOUT })
    {
        command.Press(action);
        command.Release(action);
    }
    CHECK(command.BodyWish(0, false) == (mcFwd | mcJump | mcLLookout));
    command.Answered();
    CHECK(command.BodyWish(0, false) == 0);
}

// A script presses once and lets go later: a jump lasts for as long, a step does not.
TEST(player, a_press_without_a_hold_keeps_the_jump_alone)
{
    PlayerCommand command;
    command.Press(kFWD);
    command.Press(kJUMP);
    command.Answered();
    CHECK(command.BodyWish(0, false) == mcJump);
    command.Release(kJUMP);
    command.Answered();
    CHECK(command.BodyWish(0, false) == 0);
}

TEST(player, a_hold_that_nobody_pressed_does_not_jump)
{
    PlayerCommand command;
    command.Hold(kJUMP);
    CHECK(command.BodyWish(0, false) == 0);
}

TEST(player, a_crouch_is_held_or_switched_by_the_settings)
{
    PlayerCommand command;
    command.Hold(kCROUCH);
    CHECK(command.BodyWish(0, true) == mcCrouch);
    CHECK(command.BodyWish(0, false) == 0);
}

TEST(player, a_stick_gives_the_eight_ways_and_the_pace)
{
    PlayerCommand command;
    command.Walk(pushed(0.f, -1.f));
    CHECK(command.BodyWish(0, false) == mcFwd);
    command.Walk(pushed(0.7f, 0.7f));
    CHECK(command.BodyWish(0, false) == (mcBack | mcRStrafe));
    command.Walk(pushed(0.2f, -1.f));
    CHECK(command.BodyWish(0, false) == mcFwd);
    command.Walk(pushed(0.f, -0.3f));
    CHECK(command.BodyWish(0, false) == (mcFwd | mcAccel));
    CHECK(command.BodyWish(mcCrouch, false) == mcFwd);
}

TEST(player, keys_and_a_gamepad_drive_a_seat_alike)
{
    PlayerCommand keys;
    keys.Press(kFWD);
    keys.Press(kR_STRAFE);
    CHECK_NEAR(keys.Intent().throttle, 1.f, 1e-6f);
    CHECK_NEAR(keys.Intent().steer, 1.f, 1e-6f);
    CHECK_NEAR(keys.Intent().brake, 0.f, 1e-6f);
    keys.Press(kL_STRAFE);
    CHECK_NEAR(keys.Intent().steer, 0.f, 1e-6f);

    PlayerCommand pad;
    pad.Press(kFWD, 0.4f);
    pad.Walk(pushed(-0.5f, 0.f));
    CHECK_NEAR(pad.Intent().throttle, 0.4f, 1e-6f);
    CHECK_NEAR(pad.Intent().steer, -0.5f, 1e-6f);
    pad.Answered();
    pad.Hold(kFWD, 0.9f);
    pad.Walk(pushed(0.f, 0.f));
    CHECK_NEAR(pad.Intent().throttle, 0.9f, 1e-6f);
    pad.Release(kFWD);
    pad.Answered();
    pad.Walk(pushed(0.9f, 0.2f));
    CHECK_NEAR(pad.Intent().throttle, 0.f, 1e-6f);
    CHECK_NEAR(pad.Intent().brake, 0.f, 1e-6f);
    pad.Walk(pushed(0.f, 0.8f));
    CHECK_NEAR(pad.Intent().brake, 0.8f, 1e-6f);
}

TEST(player, a_seat_hears_the_edges_once_and_what_is_held_until_it_is_let_go_of)
{
    PlayerCommand command;
    command.Press(kWPN_FIRE);
    command.Press(kENGINE);
    command.Look(0.1f, -0.2f);
    command.Look(0.1f, 0.f);
    command.Press(kCAM_2);

    ControlIntent intent = command.Intent();
    CHECK(intent.is_pressed(ControlIntent::Fire) && intent.is_held(ControlIntent::Fire));
    CHECK(intent.is_pressed(ControlIntent::Engine));
    CHECK(intent.view == 2);
    CHECK_NEAR(intent.look.x, 0.2f, 1e-6f);
    CHECK_NEAR(intent.look.y, -0.2f, 1e-6f);

    command.Answered();
    intent = command.Intent();
    CHECK(!intent.is_pressed(ControlIntent::Fire) && intent.is_held(ControlIntent::Fire));
    CHECK(intent.view == 0);
    CHECK_NEAR(intent.look.x, 0.f, 1e-6f);

    command.Release(kWPN_FIRE);
    CHECK((command.Intent().released & ControlIntent::Fire) != 0);
    command.Answered();
    CHECK(!command.Intent().is_held(ControlIntent::Fire));
}

// The key was pressed for a window, or before the seat was taken.
TEST(player, a_hold_that_nobody_pressed_pulls_no_trigger)
{
    PlayerCommand command;
    command.Hold(kWPN_FIRE);
    command.Hold(kJUMP);
    CHECK(command.Intent().held == 0);
    command.Hold(kFWD);
    CHECK_NEAR(command.Intent().throttle, 1.f, 1e-6f);
}
