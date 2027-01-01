// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The command of a player (xrGame/player/PlayerCommand.h): what held and tapped keys, a stick and the settings make of it, the
// same for every device.

#include "xrCore/xrCore.h"

#include "xrGame/base/actor_defs.h"
#include "xrGame/player/Gait.h"
#include "xrGame/player/LandingRoll.h"
#include "xrGame/player/RollMotion.h"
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

// With his hands on an obstacle he does not sprint, and behind it he does again: a key let go of or pressed on the way does
// not take it from him, but whoever goes no farther has ended it.
TEST(player, a_climb_gives_the_sprint_back)
{
    for (const u32 on_the_way : {u32(mcFwd), 0u, u32(mcFwd | mcLStrafe), u32(mcCrouch)})
    {
        Walker walker;
        walker.movement.ToggleSprint();
        walker.Updates(mcFwd, 3);
        CHECK(walker.movement.AskClimb());
        walker.Updates(on_the_way, 3);
        CHECK(walker.movement.InMotion() && !(walker.movement.Bits() & mcSprint));
        walker.movement.ToggleSprint();
        walker.movement.EndClimb();
        walker.Updates(0, 5);
        walker.Updates(mcFwd, 3);
        CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.Bits() == (mcFwd | mcSprint));
    }
    Walker walker;
    walker.movement.ToggleSprint();
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.AskClimb());
    walker.Updates(mcFwd, 3);
    walker.movement.EndClimb();
    walker.Updates(0, u32(1.f / update_time));
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.Bits() == mcFwd && !walker.movement.Switched());
}

// The crouch that began a slide or a roll is let go of later than they end.
TEST(player, a_crouch_held_on_does_not_take_the_sprint)
{
    for (const bool rolls : {false, true})
    {
        Walker walker;
        walker.movement.ToggleSprint();
        walker.Updates(mcFwd, 3);
        CHECK(rolls ? walker.movement.AskRoll(1.f) : walker.movement.AskSlide());
        walker.Updates(mcFwd | mcCrouch, u32(1.1f / update_time));
        walker.movement.EndSlide();
        walker.Updates(mcFwd | mcCrouch, u32(1.f / update_time));
        CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.Bits() == (mcFwd | mcCrouch));
        walker.Updates(mcFwd, 3);
        CHECK(walker.movement.Bits() == (mcFwd | mcSprint));
    }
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

// The jump key in a slide is the word to get up: nothing else comes out of that press, and neither a crouch that is held nor
// one that is switched on keeps him down.
TEST(player, a_jump_key_in_a_slide_stands_him_up_and_no_more)
{
    for (const bool switched : {false, true})
        for (const u32 presses_for : {1u, 60u})
        {
            Walker walker;
            const u32 crouch = switched ? 0 : u32(mcCrouch);
            walker.movement.ToggleSprint();
            walker.Updates(mcFwd, 3);
            CHECK(walker.movement.AskSlide());
            walker.Updates(mcFwd | crouch, 10);
            if (switched)
                walker.movement.ToggleCrouch();
            walker.Update(mcFwd | crouch);
            CHECK(walker.movement.Mode() == MoveMode::Slide && walker.movement.Posture() == Stance::Low);
            for (u32 i = 0; i < presses_for; ++i)
            {
                walker.Update(mcFwd | crouch | mcJump);
                CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.Posture() == Stance::Upright);
                CHECK(!walker.request.jumps && walker.movement.JumpKeySpent() && !walker.movement.JumpKeyGrips());
            }
            // He runs on, and the crouch key that is still down begins no other slide.
            walker.Updates(mcFwd | crouch, 3);
            CHECK(walker.movement.Bits() == (mcFwd | mcSprint) && walker.movement.CrouchSpent() == !switched);
            CHECK(!walker.movement.JumpKeySpent() && walker.movement.JumpKeyGrips());
            walker.Update(mcFwd | crouch | mcJump);
            CHECK(walker.request.jumps);
        }
}

TEST(player, a_crouch_is_heard_again_when_it_is_asked_for_anew)
{
    const auto get_up = [](Walker& walker)
    {
        walker.Updates(mcFwd, 3);
        CHECK(walker.movement.AskSlide());
        walker.Updates(mcFwd | mcCrouch, 3);
        walker.Update(mcFwd | mcCrouch | mcJump);
        CHECK(walker.movement.Posture() == Stance::Upright && walker.movement.CrouchSpent());
    };
    Walker let_go;
    get_up(let_go);
    let_go.Update(mcFwd);
    let_go.Update(mcFwd | mcCrouch);
    CHECK(let_go.movement.Posture() == Stance::Crouched);
    // Let go of and pressed again between two updates.
    Walker pressed;
    get_up(pressed);
    pressed.movement.HoldCrouch();
    pressed.Update(mcFwd | mcCrouch);
    CHECK(pressed.movement.Posture() == Stance::Crouched);
    Walker switched;
    get_up(switched);
    switched.movement.ToggleCrouch();
    switched.Update(mcFwd);
    CHECK(switched.movement.Posture() == Stance::Crouched);
}

// Under a pipe the slide is over all the same, and he stands up behind it, the crouch key still down.
TEST(player, who_gets_up_under_a_pipe_goes_on_low_until_there_is_room)
{
    Walker walker;
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.AskSlide());
    walker.Updates(mcFwd | mcCrouch, 3);
    walker.body.low_ceiling = true;
    walker.Updates(mcFwd | mcCrouch | mcJump, 5);
    CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.Posture() == Stance::Crouched);
    CHECK(walker.request.paced && !walker.request.jumps);
    walker.Updates(mcFwd | mcCrouch, 5);
    CHECK(walker.movement.Posture() == Stance::Crouched);
    walker.body.low_ceiling = false;
    walker.Update(mcFwd | mcCrouch);
    CHECK(walker.movement.Posture() == Stance::Upright && !walker.request.jumps);
}

// A key that was down before the slide says nothing in it, and nothing after it until it is let go of; so with a slide that
// goes over an edge.
TEST(player, a_jump_key_held_over_a_slide_is_spent)
{
    Walker walker;
    walker.Updates(mcFwd, 3);
    CHECK(walker.movement.AskSlide());
    walker.Updates(mcFwd | mcCrouch | mcJump, 5);
    CHECK(walker.movement.Mode() == MoveMode::Slide);
    walker.movement.EndSlide();
    walker.sense.support = SupportKind::None;
    walker.Updates(mcFwd | mcJump, 3);
    CHECK(walker.movement.Mode() == MoveMode::Air && !walker.request.jumps && !walker.movement.JumpKeyGrips());
    walker.Land(3.f, false, mcFwd | mcJump);
    walker.Updates(mcFwd | mcJump, 30);
    CHECK(walker.movement.JumpKeySpent() && walker.movement.Posture() == Stance::Upright && !(walker.movement.Bits() & mcJump));
    walker.Update(mcFwd);
    walker.Update(mcFwd | mcJump);
    CHECK(walker.request.jumps && walker.movement.JumpKeyGrips());
    // Pressed in the very update the slide ends by itself.
    Walker late;
    CHECK(late.movement.AskSlide());
    late.Updates(mcFwd | mcCrouch, 3);
    late.movement.EndSlide();
    late.Updates(mcFwd | mcCrouch | mcJump, 30);
    CHECK(late.movement.Posture() == Stance::Upright && !(late.movement.Bits() & mcJump) && late.movement.JumpKeySpent());
}

// The key that made a roll of a landing is not a jump at the end of it.
TEST(player, a_jump_key_held_over_a_roll_is_spent)
{
    Walker walker;
    walker.sense.support = SupportKind::None;
    walker.Updates(mcJump, 15);
    CHECK(walker.movement.AskRoll(0.2f));
    walker.Land(12.f, true, mcJump);
    walker.Updates(mcJump, 60);
    CHECK(walker.movement.Mode() == MoveMode::Ground && walker.movement.JumpKeySpent() && !(walker.movement.Bits() & mcJump));
    walker.Update(0);
    walker.Update(mcJump);
    CHECK(walker.request.jumps);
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

TEST(player, a_climb_carries_the_body_until_it_is_ended)
{
    Walker walker;
    walker.Update(mcFwd | mcCrouch);
    CHECK(walker.movement.AskClimb() && walker.movement.Carried());
    walker.Update(mcFwd);
    CHECK(walker.movement.Mode() == MoveMode::Climb && walker.movement.Bits() == mcFall);
    CHECK(!walker.request.paced && walker.request.way.magnitude() == 0.f);
    walker.Updates(mcFwd, 100);
    CHECK(walker.movement.Mode() == MoveMode::Climb);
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
    GaitSpeeds gait = GaitSpeeds::Usual();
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

TEST(player, nobody_runs_with_the_sights_up_while_he_has_ground_under_him)
{
    for (const u32 low : {0u, u32(mcCrouch)})
    {
        CHECK(isActorAccelerated(mcFwd | low, false));
        CHECK(!isActorAccelerated(mcFwd | low, true));
        CHECK(!isActorAccelerated(mcFwd | low | mcAccel, false));
    }
    // Leaning out slows a crouched one no more than he is.
    CHECK(!isActorAccelerated(mcFwd | mcRLookout, false));
    CHECK(isActorAccelerated(mcFwd | mcCrouch | mcRLookout, false));
    CHECK(!isActorAccelerated(mcFwd | mcCrouch | mcRLookout, true));
    for (const u32 off_the_ground : {mcClimb, mcJump, mcLanding, mcLanding2})
    {
        CHECK(isActorAccelerated(mcFwd | off_the_ground, true));
        CHECK(!isActorAccelerated(mcFwd | off_the_ground | mcAccel, false));
    }
}

// Of the run, less what is in the hands, or by the gear's own factors of the walk.
TEST(player, a_sprint_goes_by_the_section_of_the_actor)
{
    GaitSpeeds gait = GaitSpeeds::Usual();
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
    GaitSpeeds gait = GaitSpeeds::Usual();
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

// Knee-high from a stand and thigh-high on the run, less with a load; the jump_speed of a mod counts as it did.
TEST(player, a_jump_gets_half_way_up_a_fence_and_less_with_a_load)
{
    constexpr float gravity = 19.62f;
    GaitSpeeds gait = GaitSpeeds::Usual();
    gait.jump = 6.85f;
    const auto height = [&](float pace, float carried) { return _sqr(gait.JumpSpeed(pace, carried, gravity)) / (2.f * gravity); };
    CHECK_NEAR(height(0.f, 0.f), 1.f, 1e-4f);
    CHECK_NEAR(height(5.f, 0.f), 1.1f, 1e-4f);
    CHECK_NEAR(height(0.f, 40.f), 0.75f, 1e-4f);
    CHECK_NEAR(height(0.f, 80.f), 0.5625f, 1e-4f);
    CHECK(height(2.f, 20.f) > height(1.f, 20.f) && height(2.f, 60.f) < height(2.f, 40.f));
    gait.jump *= std::sqrt(2.f);
    CHECK_NEAR(height(0.f, 0.f), 2.f, 1e-4f);
    gait.jump_from_stand = gait.jump_on_run = 0.f;
    CHECK_NEAR(gait.JumpSpeed(3.f, 40.f, gravity), gait.jump, 1e-6f);
}

TEST(player, a_landing_roll_costs_less_the_more_the_faster)
{
    const LandingRoll& roll = LandingRoll::Usual();
    CHECK_NEAR(roll.HealthLost(14.2f, 13.f, 30.f), 0.f, 1e-6f);
    CHECK_NEAR(roll.HealthLost(17.f, 13.f, 30.f), 0.1235f, 1e-3f);
    CHECK_NEAR(roll.HealthLost(30.f, 13.f, 30.f), 1.f, 1e-6f);
    CHECK_NEAR(roll.HealthLost(30.f, 13.f, 13.f), 0.f, 1e-6f);
    // Never more than the stiff landing, and from the fourth floor on hardly less.
    float before = 0.f;
    for (float speed = 13.f; speed <= 30.f; speed += 0.5f)
    {
        const float stiff = (speed - 13.f) / 17.f, lost = roll.HealthLost(speed, 13.f, 30.f);
        CHECK(lost <= stiff + 1e-5f && lost >= before);
        CHECK(speed < 22.5f || lost > stiff * 0.9f);
        before = lost;
    }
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
