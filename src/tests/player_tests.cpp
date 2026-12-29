// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The command of a player (xrGame/player/PlayerCommand.h): what held and tapped keys, a stick and the settings make of it, the
// same for every device.

#include "xrCore/xrCore.h"

#include "xrGame/base/actor_defs.h"
#include "xrGame/player/Gait.h"
#include "xrGame/player/LandingRoll.h"
#include "xrGame/player/RollMotion.h"
#include "xrGame/player/LedgeSearch.h"
#include "xrGame/player/PlayerCommand.h"
#include "xrGame/player/PlayerMovement.h"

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

namespace
{
constexpr float update_time = 0.02f;

struct FakeBody final : StanceBody
{
    bool low_ceiling{};

    bool Take(Stance stance) override { return stance != Stance::Upright || !low_ceiling; }
};

// A player on level ground; what a test needs otherwise it sets.
struct Walker
{
    PlayerMovement movement;
    FakeBody body;
    MoveSense sense;
    MoveContact contact{.pace = 3.f};
    ControllerAxisState stick{};
    PlayerMovement::Request request;
    u32 news{};

    void Update(u32 keys)
    {
        const u32 wish = movement.Switched() | keys;
        request = movement.Plan(wish, stick, sense, body, update_time);
        news = request.news | movement.Settle(wish, sense, contact, body, update_time);
        contact.landed = false;
    }

    void Updates(u32 keys, u32 count)
    {
        while (count--)
            Update(keys);
    }

    void Land(float speed, bool hurts, u32 keys = 0)
    {
        sense.support = SupportKind::Ground;
        contact.landed = true;
        contact.speed = speed;
        contact.hurts = hurts;
        Update(keys);
    }
};

// Everything the table asks about.
struct EveryFact
{
    MoveSense sense;
    bool rolls{};
    bool climbs{};
    bool slides{};

    MoveFacts Facts() const { return {sense, rolls, climbs, slides}; }
};

xr_vector<EveryFact> every_fact()
{
    xr_vector<EveryFact> all;
    for (const SupportKind support : { SupportKind::Ground, SupportKind::Surface, SupportKind::None })
        for (u32 bits = 0; bits < 64; ++bits)
        {
            EveryFact fact;
            fact.sense.support = support;
            fact.sense.alive = !(bits & 1);
            fact.sense.seated = bits & 2;
            fact.sense.bodiless = bits & 4;
            fact.rolls = bits & 8;
            fact.climbs = bits & 16;
            fact.slides = bits & 32;
            all.push_back(fact);
        }
    return all;
}

MoveMode next_mode(MoveMode mode, const MoveFacts& facts)
{
    for (const MoveTransition& transition : PlayerMovement::Transitions())
        if ((transition.from & (1u << u32(mode))) && transition.when(facts))
            return transition.to;
    return mode;
}
} // namespace

TEST(player, every_mode_of_movement_is_reached_and_left)
{
    const xr_vector<EveryFact> facts = every_fact();
    const auto reach = [&facts](u32 from)
    {
        u32 reached = from;
        for (u32 before = 0; before != reached;)
        {
            before = reached;
            for (u32 mode = 0; mode < u32(MoveMode::Count); ++mode)
                if (reached & (1u << mode))
                    for (const EveryFact& fact : facts)
                        reached |= 1u << u32(next_mode(MoveMode(mode), fact.Facts()));
        }
        return reached;
    };
    constexpr u32 all = (1u << u32(MoveMode::Count)) - 1;
    for (u32 mode = 0; mode < u32(MoveMode::Count); ++mode)
        CHECK(reach(1u << mode) == all);
}

// Whatever is so, the movement comes to rest in one mode and does not run round the table.
TEST(player, the_table_of_modes_settles_under_any_facts)
{
    for (u32 mode = 0; mode < u32(MoveMode::Count); ++mode)
        for (const EveryFact& fact : every_fact())
        {
            // A change of mode ends what the new one is not.
            EveryFact now = fact;
            MoveMode at = MoveMode(mode);
            u32 steps = 0;
            for (MoveMode next; steps <= u32(MoveMode::Count) && (next = next_mode(at, now.Facts())) != at; ++steps)
            {
                at = next;
                now.rolls &= at == MoveMode::Roll;
                now.climbs &= at == MoveMode::Climb;
                now.slides &= at == MoveMode::Slide;
            }
            CHECK(steps <= u32(MoveMode::Count));
            if (!fact.sense.alive)
                CHECK(at == MoveMode::Dead);
            else if (fact.sense.seated)
                CHECK(at == MoveMode::Seat);
            else if (fact.sense.bodiless)
                CHECK(at == MoveMode::Flight);
        }
}

TEST(player, the_movement_is_told_in_the_bits_scripts_know)
{
    Walker walker;
    walker.Update(mcFwd | mcLStrafe);
    CHECK(walker.movement.Bits() == (mcFwd | mcLStrafe));
    CHECK(walker.request.paced && walker.request.runs);
    walker.Update(mcFwd | mcAccel);
    CHECK(walker.movement.Bits() == (mcFwd | mcAccel));
    CHECK(walker.movement.LastBits() == (mcFwd | mcLStrafe));
    CHECK(!walker.request.runs);
    walker.Update(mcFwd | mcBack | mcRStrafe);
    CHECK(walker.movement.Bits() == mcRStrafe);
    walker.sense.wades = true;
    walker.Update(mcRLookout);
    CHECK(walker.movement.Bits() == (mcRLookout | mcWade));
    walker.Update(mcRLookout | mcLLookout);
    CHECK(walker.movement.Bits() == mcWade);
    // Against a wall he stands.
    walker.contact.pace = 0.1f;
    walker.Update(mcFwd);
    CHECK(walker.movement.Bits() == mcWade);
}

TEST(player, who_may_not_walk_is_told_so_and_neither_walks_nor_jumps)
{
    Walker walker;
    walker.sense.may_walk = false;
    walker.Update(mcFwd | mcJump);
    CHECK(walker.news == PlayerMovement::Stopped);
    CHECK(walker.movement.Bits() == 0 && !walker.request.jumps && !walker.request.paced);
    walker.Update(0);
    CHECK(walker.news == 0);
    // The legs that cannot run go on at a walk.
    walker.sense.may_walk = true;
    walker.sense.may_run = false;
    walker.Update(mcFwd);
    CHECK(walker.movement.Bits() == (mcFwd | mcAccel) && !walker.request.runs);
}

// The body tells of the touch a step of the physics before it stands: an update may fall between the two.
TEST(player, a_touch_ahead_of_the_ground_leaves_no_fall_behind)
{
    Walker walker;
    walker.Update(mcJump);
    walker.sense.support = SupportKind::None;
    walker.Updates(0, 12);
    CHECK(walker.movement.Bits() == mcFall);
    walker.contact.landed = true;
    walker.contact.speed = 3.f;
    walker.Update(0);
    CHECK(walker.movement.Bits() == 0);
    walker.Update(0);
    CHECK(walker.movement.Bits() == 0);
    walker.sense.support = SupportKind::Ground;
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.Bits() == mcFwd);
}

// A climb lets go of him on the ledge, where he touches nothing anew.
TEST(player, whoever_is_set_down_on_the_ground_does_not_fall)
{
    Walker walker;
    CHECK(walker.movement.AskClimb());
    walker.Update(0);
    CHECK(walker.movement.Mode() == MoveMode::Climb);
    walker.movement.EndClimb();
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.Bits() == mcFwd);
}

// A step up is a part of the way: what he did he goes on doing.
TEST(player, a_step_up_does_not_stop_a_sprint)
{
    Walker walker;
    walker.sense.may_sprint = true;
    walker.movement.ToggleSprint();
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.AskClimb(true));
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.Mode() == MoveMode::Climb && walker.movement.Bits() == (mcFwd | mcSprint));
    walker.movement.EndClimb();
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.Bits() == (mcFwd | mcSprint));
}

TEST(player, a_slide_is_low_and_gives_the_sprint_back)
{
    Walker walker;
    walker.movement.ToggleSprint();
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.AskSlide() && walker.movement.Slides());
    walker.Updates(mcFwd | mcLStrafe | mcJump, 3);
    CHECK(walker.movement.Mode() == MoveMode::Slide && walker.movement.Posture() == Stance::Low);
    CHECK(fis_zero(walker.request.way.x) && !(walker.movement.Bits() & mcSprint));
    CHECK(!walker.request.jumps && !walker.movement.AskClimb() && !walker.movement.AskRoll(1.f));
    // Under a pipe he stays down until he is out.
    walker.body.low_ceiling = true;
    walker.movement.EndSlide();
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.Posture() != Stance::Upright);
    walker.body.low_ceiling = false;
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.Posture() == Stance::Upright && walker.movement.Bits() == (mcFwd | mcSprint));
}

TEST(player, a_jump_ends_in_a_fall_and_a_landing)
{
    Walker walker;
    walker.Update(mcJump);
    CHECK(walker.request.jumps && walker.movement.Bits() == mcJump);
    walker.sense.support = SupportKind::None;
    walker.Updates(mcJump, 5);
    CHECK(walker.movement.Bits() == mcJump && !walker.request.jumps);
    walker.Updates(mcJump, 7);
    CHECK(walker.movement.Bits() == mcFall);
    walker.Land(6.f, false, mcJump);
    CHECK(walker.news == PlayerMovement::LandedSoft && walker.movement.Bits() == mcLanding);
    walker.Updates(mcJump, 6);
    CHECK(walker.movement.Bits() == 0);
    // The key is still down: he jumps again only after it was let go of.
    walker.Updates(mcJump, 50);
    CHECK(walker.movement.JumpKeySpent() && walker.movement.Bits() == 0);
    walker.Update(0);
    walker.Update(mcJump);
    CHECK(walker.request.jumps);
}

TEST(player, a_landing_is_felt_by_its_speed_and_its_hurt)
{
    Walker walker;
    walker.sense.support = SupportKind::None;
    walker.Updates(0, 15);
    walker.Land(3.f, false);
    CHECK(walker.news == 0 && walker.movement.Bits() == 0);

    walker.sense.support = SupportKind::None;
    walker.Updates(0, 15);
    walker.Land(12.f, true);
    CHECK(walker.news == PlayerMovement::LandedHard && walker.movement.Bits() == mcLanding2);
    walker.Updates(mcLLookout, 10);
    CHECK(walker.movement.Bits() == mcLanding2);
    walker.Updates(mcLLookout, 7);
    CHECK(walker.movement.Bits() == mcLLookout);

    // A step down is no fall.
    walker.sense.support = SupportKind::None;
    walker.Updates(0, 5);
    walker.Land(6.f, false);
    CHECK(walker.news == 0);
}

TEST(player, a_body_off_the_ground_keeps_its_gait)
{
    Walker walker;
    walker.Update(mcFwd | mcAccel);
    walker.sense.support = SupportKind::None;
    walker.Update(mcRStrafe);
    CHECK(walker.movement.Mode() == MoveMode::Air);
    CHECK(walker.movement.Bits() == (mcFwd | mcAccel));
    CHECK(!walker.request.paced);
    CHECK_NEAR(walker.request.way.x, 1.f, 1e-6f);
}

TEST(player, a_sprint_is_straight_on_and_ends_with_the_way)
{
    Walker walker;
    walker.movement.ToggleSprint();
    walker.Update(mcFwd);
    CHECK(walker.movement.Bits() == (mcFwd | mcSprint));
    walker.Update(mcFwd | mcLStrafe);
    CHECK(walker.movement.Bits() == (mcFwd | mcLStrafe | mcSprint));
    walker.Update(mcFwd | mcLStrafe);
    CHECK(walker.movement.Bits() == (mcFwd | mcLStrafe));
    walker.Update(mcFwd);
    walker.Update(mcFwd);
    CHECK(walker.movement.Bits() == (mcFwd | mcSprint));
    // Out of breath he runs, and sprints on with the next one.
    walker.sense.may_sprint = false;
    walker.Update(mcFwd);
    CHECK(walker.movement.Bits() == mcFwd && walker.movement.Switched() == mcSprint);
    walker.sense.may_sprint = true;
    walker.Update(0);
    CHECK(walker.movement.Switched() == 0);
    walker.Update(mcFwd);
    CHECK(walker.movement.Bits() == mcFwd);
}

TEST(player, a_crouch_stands_up_only_where_there_is_room)
{
    Walker walker;
    walker.Update(mcCrouch);
    CHECK(walker.movement.Posture() == Stance::Crouched && walker.movement.Bits() == mcCrouch);
    walker.Update(mcCrouch | mcAccel);
    CHECK(walker.movement.Posture() == Stance::Low && walker.movement.Bits() == (mcCrouch | mcAccel));
    walker.body.low_ceiling = true;
    walker.Update(0);
    CHECK(walker.movement.Posture() == Stance::Crouched && walker.movement.Bits() == mcCrouch);
    walker.body.low_ceiling = false;
    walker.Update(0);
    CHECK(walker.movement.Posture() == Stance::Upright && walker.movement.Bits() == 0);

    walker.movement.ToggleCrouch();
    walker.movement.ToggleLowCrouch();
    CHECK(walker.movement.Switched() == (mcCrouch | mcAccel));
    walker.movement.HoldCrouch();
    CHECK(walker.movement.Switched() == 0);

    walker.movement.Reset(Stance::Low, true, true);
    CHECK(walker.movement.CrouchStays() && walker.movement.Bits() == (mcCrouch | mcAccel));
}

TEST(player, a_ladder_takes_the_hands_and_the_sprint)
{
    Walker walker;
    walker.movement.ToggleSprint();
    walker.Update(mcFwd | mcCrouch);
    walker.movement.ToggleSprint();
    walker.sense.support = SupportKind::Surface;
    walker.Update(mcFwd);
    CHECK(walker.news == PlayerMovement::LadderTaken && walker.movement.Mode() == MoveMode::Ladder);
    CHECK(walker.movement.Bits() == (mcFwd | mcClimb));
    walker.Update(mcFwd | mcCrouch);
    CHECK(walker.news == 0 && walker.movement.Posture() == Stance::Upright);
    CHECK(!walker.movement.AskRoll(1.f));
    // Under a low opening at its end he gets lower, and up again on the way back.
    walker.sense.lowered = Stance::Crouched;
    walker.Update(mcFwd);
    walker.Update(mcFwd);
    CHECK(walker.movement.Mode() == MoveMode::Ladder && walker.movement.Posture() == Stance::Crouched);
    walker.sense.lowered = Stance::Upright;
    walker.Update(mcBack);
    CHECK(walker.movement.Posture() == Stance::Upright);
    walker.sense.support = SupportKind::Ground;
    walker.Update(0);
    CHECK(walker.news == PlayerMovement::LadderLeft && walker.movement.Bits() == 0);
}

TEST(player, a_landing_roll_goes_forward_in_a_crouch_and_ends_by_itself)
{
    Walker walker;
    walker.sense.support = SupportKind::None;
    walker.Updates(0, 15);
    CHECK(walker.movement.AskRoll(1.f));
    CHECK(!walker.movement.AskClimb());
    walker.Land(15.f, true, mcJump);
    CHECK(walker.movement.Mode() == MoveMode::Roll);
    walker.Update(mcBack | mcJump | mcLLookout);
    CHECK(walker.movement.Bits() == (mcFwd | mcCrouch | mcLanding2));
    CHECK(!walker.request.jumps && walker.movement.RollShare() > 0.f);
    walker.Updates(0, 45);
    CHECK(walker.movement.Rolls() && walker.news == 0);
    u32 ended = 0;
    for (u32 i = 0; i < 10; ++i)
    {
        walker.Update(0);
        ended += !!(walker.news & PlayerMovement::RollEnded);
    }
    CHECK(ended == 1 && !walker.movement.Rolls());
    CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.Bits() == 0);
}

TEST(player, a_seat_and_death_end_what_the_body_did)
{
    Walker walker;
    walker.Update(mcFwd | mcCrouch);
    CHECK(walker.movement.AskRoll(1.f));
    walker.sense.seated = true;
    CHECK(walker.movement.Follow(walker.sense) == PlayerMovement::RollEnded);
    CHECK(walker.movement.Mode() == MoveMode::Seat && walker.movement.Bits() == mcCrouch);
    CHECK(!walker.movement.AskRoll(1.f) && !walker.movement.AskClimb());
    walker.sense.seated = false;
    walker.Update(0);
    CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.Posture() == Stance::Upright);

    walker.movement.ToggleSprint();
    walker.Update(mcFwd);
    walker.sense.alive = false;
    walker.movement.Follow(walker.sense);
    CHECK(walker.movement.Bits() == 0 && walker.movement.Switched() == 0);
    walker.Update(mcFwd | mcJump);
    CHECK(walker.movement.Mode() == MoveMode::Dead && walker.movement.Bits() == 0 && !walker.request.jumps);
}

// A script may give a killed one his health back: a dead turn between two living ones costs him nothing.
TEST(player, who_lives_again_walks_again)
{
    Walker walker;
    walker.Update(mcFwd);
    walker.sense.alive = false;
    walker.Update(mcFwd);
    CHECK(walker.movement.Mode() == MoveMode::Dead);
    walker.sense.alive = true;
    walker.Update(mcFwd);
    CHECK(walker.movement.Mode() == MoveMode::Ground);
    CHECK((walker.movement.Bits() & mcFwd) && walker.request.paced);
    walker.Update(mcFwd | mcCrouch);
    CHECK(walker.movement.Posture() == Stance::Crouched);

    // Killed in a seat and still in it, he is in it again.
    walker.sense.alive = false;
    walker.Update(0);
    walker.sense.alive = walker.sense.seated = true;
    walker.Update(0);
    CHECK(walker.movement.Mode() == MoveMode::Seat);
}

TEST(player, a_climb_carries_the_body_for_as_long_as_it_is_placed)
{
    Walker walker;
    walker.Update(mcFwd | mcCrouch);
    CHECK(walker.movement.AskClimb() && walker.movement.Carried());
    walker.Update(mcFwd);
    CHECK(walker.movement.Mode() == MoveMode::Climb && walker.movement.Bits() == mcFall);
    CHECK(!walker.request.paced && walker.request.way.magnitude() == 0.f);
    for (u32 i = 0; i < 100; ++i)
    {
        walker.movement.KeepClimbing();
        walker.Update(mcFwd);
    }
    CHECK(walker.movement.Mode() == MoveMode::Climb);
    // A script that has stopped half way does not leave him in the air.
    walker.Updates(mcFwd, 30);
    CHECK(walker.movement.Mode() != MoveMode::Climb && !walker.movement.Carried());

    CHECK(walker.movement.AskClimb());
    walker.movement.Follow(walker.sense);
    walker.movement.EndClimb();
    walker.movement.Follow(walker.sense);
    walker.movement.Placed();
    CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.Bits() == 0);
}

// The key that has brought him to the wall jumps from the top only after it was let go of.
TEST(player, a_climb_minds_the_key_of_the_jump)
{
    for (const bool released : { false, true })
    {
        Walker walker;
        walker.Update(mcJump);
        CHECK(walker.request.jumps && walker.movement.AskClimb());
        for (u32 i = 0; i < 50; ++i)
        {
            walker.movement.KeepClimbing();
            walker.Update(released && i > 25 ? 0u : u32(mcJump));
            CHECK(!walker.request.jumps);
        }
        walker.movement.EndClimb();
        walker.movement.Follow(walker.sense);
        walker.movement.Placed();
        bool jumps = false;
        for (u32 i = 0; i < 50; ++i)
        {
            walker.Update(mcJump);
            jumps |= walker.request.jumps;
        }
        CHECK(jumps == released);
    }
}

TEST(player, a_gait_is_a_share_of_the_walk)
{
    GaitSpeeds gait;
    gait.walk = 17.f;
    gait.walk_back = 0.8f;
    gait.walk_strafe = 0.9f;
    gait.run = 2.f;
    gait.run_back = 1.5f;
    gait.crouch = 0.4f;
    gait.climb = 0.7f;
    gait.sprint = 1.5f;
    const GaitLoad light{.carried = 10.f, .carried_freely = 50.f};
    CHECK_NEAR(gait.Share(mcFwd | mcAccel, false, light), 1.f, 1e-5f);
    CHECK_NEAR(gait.Share(mcBack | mcAccel, false, light), 0.8f, 1e-5f);
    CHECK_NEAR(gait.Share(mcLStrafe | mcAccel, false, light), 0.9f, 1e-5f);
    CHECK_NEAR(gait.Share(mcLStrafe | mcCrouch, true, light), 0.8f, 1e-5f);
    CHECK_NEAR(gait.Share(mcFwd, true, light), 2.f, 1e-5f);
    CHECK_NEAR(gait.Share(mcBack, true, light), 1.5f, 1e-5f);
    CHECK_NEAR(gait.Share(mcFwd | mcClimb, true, light), 1.4f, 1e-5f);

    // Ten kilograms over: 10 x 50 x 0.0015 of the way to the slowest.
    const GaitLoad heavy{.carried = 60.f, .carried_freely = 50.f};
    CHECK_NEAR(gait.Share(mcFwd, true, heavy), std::lerp(2.f, 0.3f, 0.75f), 1e-5f);
    CHECK_NEAR(gait.Share(mcFwd | mcAccel, false, heavy), std::lerp(1.f, 0.3f, 0.75f), 1e-5f);

    GaitLoad wet = light;
    wet.water = 0.5f;
    wet.water_pace = 0.4f;
    wet.backpack = 0.5f;
    CHECK_NEAR(gait.Share(mcFwd, true, wet), 2.f * 0.7f * 0.5f, 1e-5f);
}

// Of the run, less what is in the hands, or by the gear's own factors of the walk.
TEST(player, a_sprint_goes_by_the_section_of_the_actor)
{
    GaitSpeeds gait;
    gait.run = 2.f;
    gait.sprint = 1.5f;
    GaitLoad load{.carried_freely = 50.f, .in_hands = 4.f, .weapon = 4.f, .outfit = 10.f};
    CHECK_NEAR(gait.Share(mcFwd | mcSprint, true, load), 2.f * 1.1f, 1e-5f);
    load.in_hands = 40.f;
    CHECK_NEAR(gait.Share(mcFwd | mcSprint, true, load), 2.f * 1.f, 1e-5f);

    gait.sprint = 3.f;
    gait.sprint_gear = GaitSpeeds::SprintGear{0.05f, 0.03f};
    CHECK_NEAR(gait.Share(mcFwd | mcSprint, true, load), 2.5f, 1e-5f);
    load.weapon = 100.f;
    CHECK_NEAR(gait.Share(mcFwd | mcSprint, true, load), 1.5f, 1e-5f);
}

TEST(player, a_stick_paces_the_gait_it_makes)
{
    GaitSpeeds gait;
    gait.run = 2.f;
    CHECK_NEAR(gait.StickShare(0.f, mcFwd, false), 1.f, 1e-6f);
    CHECK_NEAR(gait.StickShare(0.6f, mcFwd | mcSprint, false), 1.f, 1e-6f);
    CHECK_NEAR(gait.StickShare(0.5f, mcFwd | mcCrouch, false), 0.55f, 1e-6f);
    CHECK_NEAR(gait.StickShare(0.3f, mcFwd | mcAccel, false), 0.6f, 1e-6f);
    CHECK_NEAR(gait.StickShare(0.6f, mcFwd, true), 1.f, 1e-6f);
    // A run begins at the pace of the walk, with no step between them.
    CHECK_NEAR(gait.StickShare(0.5f, mcFwd, false), 0.5f, 1e-6f);
    CHECK_NEAR(gait.StickShare(1.f, mcFwd, false), 1.f, 1e-6f);
}

TEST(player, a_landing_roll_costs_less_the_more_the_faster)
{
    const LandingRoll roll;
    CHECK_NEAR(roll.HealthLost(17.f, 13.f, 30.f), 0.f, 1e-6f);
    CHECK_NEAR(roll.HealthLost(20.f, 13.f, 30.f), 0.071f, 1e-3f);
    CHECK_NEAR(roll.HealthLost(25.f, 13.f, 30.f), 0.239f, 1e-3f);
    CHECK_NEAR(roll.HealthLost(30.f, 13.f, 30.f), 0.407f, 1e-3f);
    CHECK_NEAR(roll.HealthLost(30.f, 13.f, 13.f), 0.f, 1e-6f);
    CHECK_NEAR(roll.MeanSpeed(), 1.8f, 1e-6f);
}

// The table that ships: the view goes round once and comes to the level, nothing in it jumps, the legs are long enough
// for it, and the speeds of its moments make the way of the whole.
TEST(player, a_landing_roll_is_one_whole_motion)
{
    const CInifile settings(GRIZZLY_TESTS_FOLDER
        "/../../packaging/dead-air-x64/compatibility/gamedata/configs/items/items/items_anm_landing_roll.ltx");
    RollMotion motion;
    CHECK(!motion.Load(settings, "item_anm_landing_roll") && !motion);
    CHECK(motion.Load(settings, "landing_roll") && motion);

    const RollMotion::Start start{deg2rad(-30.f), 0.8f, -0.4f};
    const BodyPose first = motion.At(0.f, start, 1.f, false), last = motion.At(1.f, start, 1.f, false);
    CHECK_NEAR(first.eye.turn, start.turn, 1e-5f);
    CHECK_NEAR(first.eye.place.y, start.height, 1e-5f);
    CHECK_NEAR(last.eye.turn, PI_MUL_2, 1e-4f);
    CHECK_NEAR(last.eye.place.z, 0.f, 1e-4f);
    CHECK_NEAR(last.eye.bank, 0.f, 1e-5f);
    CHECK_NEAR(first.hips.place.z, start.body, 1e-4f);
    CHECK_NEAR(last.hips.place.z, start.body, 0.03f);

    constexpr u32 parts = 240;
    BodyPose before = first;
    float way = 0.f;
    for (u32 i = 1; i <= parts; ++i)
    {
        const float share = float(i) / float(parts);
        const BodyPose now = motion.At(share, start, 1.f, false);
        CHECK(now.eye.place.y > 0.05f && now.eye.place.distance_to(before.eye.place) < 0.08f);
        CHECK(_abs(now.eye.turn - before.eye.turn) < deg2rad(8.f));
        for (const BodyPose::Side side : {BodyPose::Left, BodyPose::Right})
        {
            CHECK(now.feet[side].place.y > 0.09f && now.hands[side].y > 0.05f);
            CHECK(now.feet[side].place.distance_to(now.hips.place) < 0.95f);
            CHECK(now.feet[side].place.distance_to(before.feet[side].place) < 0.08f);
            // Of who stands on it, a boot does not slide.
            if (share < 0.12f)
                CHECK_NEAR(now.feet[side].place.z + motion.Way(share), start.body, 0.1f);
        }
        way += motion.Pace(share - 0.5f / float(parts)) / float(parts);
        before = now;
    }
    CHECK_NEAR(way, 1.f, 1e-3f);

    // Under a low ceiling he goes the same way and ends lower.
    constexpr float low = 0.6f;
    CHECK_NEAR(motion.At(0.5f, start, low, false).eye.place.y, motion.At(0.5f, start, 1.f, false).eye.place.y, 1e-5f);
    for (u32 i = parts / 2; i <= parts; ++i)
    {
        const BodyPose under = motion.At(float(i) / float(parts), start, low, false);
        CHECK(under.eye.place.y < low + 1e-4f && under.hips.place.y > 0.15f && under.hips.place.y < low);
        CHECK(under.hands[BodyPose::Left].y > 0.05f && under.hands[BodyPose::Right].y > 0.05f);
    }

    const BodyPose right = motion.At(0.35f, start, 1.f, false), left = motion.At(0.35f, start, 1.f, true);
    CHECK_NEAR(left.eye.bank, -right.eye.bank, 1e-6f);
    CHECK_NEAR(left.hands[BodyPose::Left].distance_to(right.hands[BodyPose::Left]), 0.f, 1e-6f);
    CHECK_NEAR(RollMotion::MotionsLeft(0.f), 1.f, 1e-6f);
    CHECK_NEAR(RollMotion::MotionsLeft(0.4f), 0.f, 1e-6f);
    CHECK_NEAR(RollMotion::MotionsLeft(1.f), 1.f, 1e-6f);
}

namespace
{
struct LedgeBox
{
    Fvector low, high;
    bool holds{true};
};

// Boxes, seen from outside.
class LedgeBoxes final : public LedgeFaces
{
public:
    LedgeBoxes(std::initializer_list<LedgeBox> boxes) : m_boxes(boxes) {}

    bool Meet(const Fvector& from, const Fvector& dir, float range, LedgeFace& face) const override
    {
        bool met = false;
        for (const LedgeBox& box : m_boxes)
        {
            float enters = -flt_max, leaves = flt_max;
            Fvector normal{};
            for (u32 axis = 0; axis < 3; ++axis)
            {
                if (fis_zero(dir[axis]))
                {
                    if (from[axis] <= box.low[axis] || from[axis] >= box.high[axis])
                        enters = flt_max;
                    continue;
                }
                float near_side = (box.low[axis] - from[axis]) / dir[axis];
                float far_side = (box.high[axis] - from[axis]) / dir[axis];
                if (near_side > far_side)
                    std::swap(near_side, far_side);
                if (near_side > enters)
                {
                    enters = near_side;
                    normal.set(0.f, 0.f, 0.f);
                    normal[axis] = dir[axis] > 0.f ? -1.f : 1.f;
                }
                leaves = _min(leaves, far_side);
            }
            if (enters < 0.f || enters >= leaves || enters > range)
                continue;
            range = enters;
            face = {enters, normal, box.holds};
            met = true;
        }
        return met;
    }

private:
    xr_vector<LedgeBox> m_boxes;
};

// A block 0.6 m ahead, as wide as a wall.
LedgeBox block(float height) { return {{-1.f, 0.f, 0.6f}, {1.f, height, 3.f}}; }

constexpr Fvector ledge_eye{0.f, 1.7f, 0.f};
constexpr Fvector looks_up{0.f, 0.5f, 0.8660254f};
constexpr Fvector looks_ahead{0.f, 0.f, 1.f};

bool finds(LedgeSearch& search, const LedgeBoxes& boxes, const Fvector& look = looks_up)
{
    return search.Find(BodyFrame(), ledge_eye, look, boxes);
}
} // namespace

TEST(player, a_ledge_is_the_top_of_a_wall_within_reach)
{
    LedgeSearch search;
    CHECK(finds(search, {block(2.f)}));
    CHECK_NEAR(search.height, 2.f, 1e-4f);
    CHECK_NEAR(search.top.y, 2.f, 1e-4f);
    CHECK(search.top.z > 0.6f && search.top.z < 0.7f && search.wall.z < 0.6f && search.wall.z > 0.5f);
    CHECK_NEAR(search.pass.y, 2.15f, 1e-4f);
    CHECK_NEAR(search.pass.z, search.wall.z, 1e-4f);
    CHECK_NEAR(search.normal.y, 1.f, 1e-6f);
    CHECK(!xr_strcmp(search.miss, ""));

    search.by_gaze = false;
    CHECK(!finds(search, {block(1.3f)}) && !finds(search, {block(2.6f)}));
    CHECK(!finds(search, {{{-1.f, 0.f, 1.5f}, {1.f, 2.f, 3.f}}}));
    CHECK(!xr_strcmp(search.miss, "no point"));
}

TEST(player, a_ledge_is_looked_for_no_higher_than_the_look)
{
    LedgeSearch search;
    CHECK(!finds(search, {block(2.f)}, looks_ahead));
    CHECK(finds(search, {block(1.6f)}, looks_ahead));
    // Who looks down looks as high as his head, wherever the eye is.
    CHECK(finds(search, {block(1.6f)}, {0.f, -0.5f, 0.8660254f}));
    search.headroom = 1.5f;
    CHECK(!finds(search, {block(1.6f)}, {0.f, -0.5f, 0.8660254f}));

    search = {};
    search.by_gaze = false;
    CHECK(finds(search, {block(2.f)}, looks_ahead));
}

TEST(player, a_ledge_has_room_and_a_way_up_and_holds_the_body)
{
    LedgeSearch search;
    CHECK(!finds(search, {block(2.f), {{-1.f, 3.5f, -1.f}, {1.f, 4.f, 3.f}}}));
    CHECK(!xr_strcmp(search.miss, "no room"));
    CHECK(finds(search, {block(2.f), {{-1.f, 3.8f, -1.f}, {1.f, 4.f, 3.f}}}));
    CHECK_NEAR(search.room, search.headroom, 1e-6f);

    search.low_room = 1.3f;
    CHECK(finds(search, {block(2.f), {{-1.f, 3.5f, -1.f}, {1.f, 4.f, 3.f}}}));
    CHECK_NEAR(search.room, 1.5f, 1e-4f);
    CHECK(!finds(search, {block(2.f), {{-1.f, 3.2f, -1.f}, {1.f, 4.f, 3.f}}}));
    CHECK(!xr_strcmp(search.miss, "no room"));
    search = {};

    LedgeBox leaves = block(2.f);
    leaves.holds = false;
    CHECK(!finds(search, {leaves}));
    CHECK(!xr_strcmp(search.miss, "no room"));

    CHECK(!finds(search, {block(2.f), {{-1.f, 0.f, 0.2f}, {1.f, 1.3f, 0.25f}}}));
    CHECK(!xr_strcmp(search.miss, "path blocked"));
}

TEST(player, a_rim_is_no_ledge_for_who_wants_a_wide_one)
{
    const LedgeBoxes rim{{{-1.f, 0.f, 0.6f}, {1.f, 2.f, 0.66f}}, {{-1.f, 0.f, 0.66f}, {1.f, 1.7f, 3.f}}};
    LedgeSearch search;
    CHECK(!finds(search, rim));
    search.wide = false;
    CHECK(finds(search, rim));
    CHECK_NEAR(search.height, 2.f, 1e-4f);
}

// The up is the body's: the same block before one who stands on a wall.
TEST(player, a_ledge_is_found_from_any_ground)
{
    BodyFrame feet;
    feet.up.set(1.f, 0.f, 0.f);
    feet.forward.set(0.f, 1.f, 0.f);
    LedgeSearch search;
    CHECK(search.Find(feet, {1.7f, 0.f, 0.f}, {0.5f, 0.8660254f, 0.f}, LedgeBoxes{{{0.f, 0.6f, -1.f}, {2.f, 3.f, 1.f}}}));
    CHECK_NEAR(search.height, 2.f, 1e-4f);
    CHECK_NEAR(search.top.x, 2.f, 1e-4f);
    CHECK_NEAR(search.pass.x, 2.15f, 1e-4f);
}
