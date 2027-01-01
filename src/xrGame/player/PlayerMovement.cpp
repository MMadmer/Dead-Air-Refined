// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/PlayerMovement.h"

#include "base/actor_defs.h"
#include "xrCore/Tuning.h"

using namespace ACTOR_DEFS;

namespace
{
// configs\engine\player_gait.ltx
struct PlayerFootingData
{
    float soft_landing, hard_landing, felt_landing;
    float jump_rest, jump_takeoff;
    float falls_after, stands_below, resumes_within;

    void Read(const Tuning::Section& in)
    {
        in(soft_landing, "soft_landing");
        in(hard_landing, "hard_landing");
        in(felt_landing, "felt_landing");
        in(jump_rest, "jump_rest");
        in(jump_takeoff, "jump_takeoff");
        in(falls_after, "falls_after");
        in(stands_below, "stands_below");
        in(resumes_within, "resumes_within");
    }
};
const Tuning::Table<PlayerFootingData> g_footing{"engine_player_footing"};

constexpr u32 in_mode(MoveMode mode) { return 1u << u32(mode); }

constexpr u32 walking_modes =
    in_mode(MoveMode::Ground) | in_mode(MoveMode::Air) | in_mode(MoveMode::Ladder) | in_mode(MoveMode::Roll) |
    in_mode(MoveMode::Slide);
constexpr u32 outside_modes = walking_modes | in_mode(MoveMode::Climb) | in_mode(MoveMode::Flight);
constexpr u32 living_modes = outside_modes | in_mode(MoveMode::Seat);
constexpr u32 motion_modes = in_mode(MoveMode::Climb) | in_mode(MoveMode::Slide) | in_mode(MoveMode::Roll);
constexpr u32 loose_modes = in_mode(MoveMode::Ground) | in_mode(MoveMode::Air);

// The first line that holds is taken.
constexpr MoveTransition move_transitions[]{
    {living_modes, MoveMode::Dead, [](const MoveFacts& facts) { return !facts.sense.alive; }},
    {in_mode(MoveMode::Dead), MoveMode::Ground, [](const MoveFacts& facts) { return facts.sense.alive; }},
    {outside_modes, MoveMode::Seat, [](const MoveFacts& facts) { return facts.sense.seated; }},
    {in_mode(MoveMode::Seat), MoveMode::Ground, [](const MoveFacts& facts) { return !facts.sense.seated; }},

    {walking_modes | in_mode(MoveMode::Climb), MoveMode::Flight,
        [](const MoveFacts& facts) { return facts.sense.bodiless; }},
    {in_mode(MoveMode::Flight), MoveMode::Air, [](const MoveFacts& facts) { return !facts.sense.bodiless; }},

    {loose_modes | in_mode(MoveMode::Ladder), MoveMode::Climb, [](const MoveFacts& facts) { return facts.climbs; }},
    {in_mode(MoveMode::Climb), MoveMode::Air, [](const MoveFacts& facts) { return !facts.climbs; }},

    {loose_modes, MoveMode::Roll, [](const MoveFacts& facts) { return facts.rolls; }},
    {in_mode(MoveMode::Roll), MoveMode::Ground, [](const MoveFacts& facts) { return !facts.rolls; }},

    {in_mode(MoveMode::Ground), MoveMode::Slide, [](const MoveFacts& facts) { return facts.slides; }},
    {in_mode(MoveMode::Slide), MoveMode::Ground, [](const MoveFacts& facts) { return !facts.slides; }},

    {loose_modes, MoveMode::Ladder, [](const MoveFacts& facts) { return facts.sense.support == SupportKind::Surface; }},
    {in_mode(MoveMode::Air) | in_mode(MoveMode::Ladder), MoveMode::Ground,
        [](const MoveFacts& facts) { return facts.sense.support == SupportKind::Ground; }},
    {in_mode(MoveMode::Ground) | in_mode(MoveMode::Ladder), MoveMode::Air,
        [](const MoveFacts& facts) { return facts.sense.support == SupportKind::None; }},
};
} // namespace

bool isActorAccelerated(u32 state, bool aims)
{
    if (state & mcAccel)
        return false;
    if (state & (mcClimb | mcJump | mcLanding | mcLanding2))
        return true;
    return !aims && ((state & mcCrouch) || !(state & mcLookout));
}

std::span<const MoveTransition> PlayerMovement::Transitions() { return move_transitions; }

void PlayerMovement::Reset(Stance stance, bool slow, bool crouch_stays)
{
    *this = {};
    m_stance = stance;
    m_slow = slow;
    m_crouch_on = crouch_stays && Crouches();
    m_last = Bits();
}

u32 PlayerMovement::Follow(const MoveSense& sense)
{
    u32 news = 0;
    for (u32 step = 0; step < u32(MoveMode::Count); ++step)
    {
        const auto next = std::ranges::find_if(move_transitions, [&](const MoveTransition& transition)
            { return (transition.from & in_mode(m_mode)) && transition.when({sense, m_rolls, m_climbs, m_slides}); });
        if (next == std::end(move_transitions))
            break;
        news |= Change(next->to);
    }
    return news;
}

u32 PlayerMovement::Change(MoveMode to)
{
    u32 news = 0;
    if (m_mode == MoveMode::Ladder)
        news |= LadderLeft;
    // A roll that was asked for and never came to be ends like one that did.
    if (to != MoveMode::Roll && (m_rolls || m_mode == MoveMode::Roll))
    {
        m_rolls = false;
        news |= RollEnded;
    }
    if (in_mode(m_mode) & motion_modes)
        m_resume_left = g_footing->resumes_within;
    if (to != MoveMode::Climb)
        m_climbs = m_strides = false;
    if (to != MoveMode::Slide)
        m_slides = false;

    m_mode = to;
    m_time = 0.f;
    switch (to)
    {
    case MoveMode::Ladder:
        m_sprint = false;
        news |= LadderTaken;
        break;
    case MoveMode::Climb:
        if (m_strides)
        {
            Placed();
            break;
        }
        [[fallthrough]];
    case MoveMode::Flight:
        // Nothing is under the feet, and it shows.
        Rest();
        m_leap = Leap::Fall;
        break;
    case MoveMode::Seat: Rest(); break;
    case MoveMode::Dead:
        Rest();
        SwitchOff();
        break;
    default: break;
    }
    return news;
}

// A crouched body has a lower box, and stands up once it is on its feet again.
void PlayerMovement::Rest()
{
    m_ways = m_lean = 0;
    m_slow = m_sprint = m_turns = m_wades = false;
    Placed();
}

void PlayerMovement::Placed()
{
    m_leap = Leap::None;
    m_landing = Landing::None;
    m_landing_left = 0.f;
    m_air_time = 0.f;
}

bool PlayerMovement::AskRoll(float time)
{
    if (!(in_mode(m_mode) & loose_modes) || m_climbs || time <= 0.f)
        return false;
    m_slides = false;
    m_roll_time = time;
    return m_rolls = true;
}

bool PlayerMovement::MayClimb() const
{
    return (in_mode(m_mode) & (loose_modes | in_mode(MoveMode::Ladder))) && !m_rolls;
}

bool PlayerMovement::AskSlide()
{
    m_slides = m_mode == MoveMode::Ground && !m_rolls && !m_climbs;
    // A key that is down already was not pressed in the slide.
    if (m_slides)
        SpendJumpKey();
    return m_slides;
}

void PlayerMovement::GetUp()
{
    m_slides = false;
    HoldCrouch();
    m_crouch_spent = true;
}

bool PlayerMovement::AskClimb(bool strides)
{
    if (!MayClimb())
        return false;
    m_slides = false;
    m_strides = strides;
    return m_climbs = true;
}

float PlayerMovement::RollShare() const
{
    return m_mode == MoveMode::Roll ? clampr(m_time / m_roll_time, 0.f, 1.f) : 0.f;
}

void PlayerMovement::ToggleCrouch()
{
    m_crouch_on = !m_crouch_on;
    m_low_on = m_crouch_spent = false;
}

void PlayerMovement::RenewKeys(u32 wish)
{
    if (!(wish & mcJump))
        m_jump_spent = m_grip_spent = false;
    if (!(wish & mcCrouch))
        m_crouch_spent = false;
}

u32 PlayerMovement::Switched() const
{
    u32 state = 0;
    if (m_sprint_on)
        state |= mcSprint;
    if (m_crouch_on)
        state |= m_low_on ? mcCrouch | mcAccel : mcCrouch;
    return state;
}

u32 PlayerMovement::Bits() const
{
    if (m_mode == MoveMode::Dead)
        return 0;

    u32 state = m_ways | m_lean;
    const auto add = [&state](bool is, u32 bit)
    {
        if (is)
            state |= bit;
    };
    add(Crouches(), mcCrouch);
    add(m_slow, mcAccel);
    add(m_sprint, mcSprint);
    add(m_turns, mcTurn);
    add(m_wades, mcWade);
    add(m_leap == Leap::Jump, mcJump);
    add(m_leap == Leap::Fall, mcFall);
    add(m_landing == Landing::Soft, mcLanding);
    add(m_landing == Landing::Hard, mcLanding2);
    add(m_mode == MoveMode::Ladder, mcClimb);
    return state;
}

PlayerMovement::Request PlayerMovement::Plan(
    u32 wish, const ControllerAxisState& stick, const MoveSense& sense, StanceBody& body, float dt)
{
    m_last = Bits();
    m_time += dt;
    m_slowdown = _max(m_slowdown - dt, 0.f);
    if (m_mode == MoveMode::Roll && m_time >= m_roll_time)
        m_rolls = false;
    if (m_mode == MoveMode::Slide && (wish & mcJump))
    {
        if (!m_jump_spent)
            GetUp();
        // Held on over the end of the slide it does nothing either.
        SpendJumpKey();
    }

    Request request;
    request.news = Follow(sense);
    if (!(in_mode(m_mode) & walking_modes))
        return request;

    if (m_crouch_spent)
        wish &= ~mcCrouch;
    const bool rolls = m_mode == MoveMode::Roll, slides = m_mode == MoveMode::Slide;
    if (rolls)
        wish = mcCrouch | mcFwd;
    else if (slides)
        wish = mcCrouch | mcAccel | mcFwd;
    else if (!sense.may_walk && (wish & mcAnyMove))
    {
        wish &= ~(mcAnyMove | mcJump);
        m_ways = 0;
        request.news |= Stopped;
    }
    m_wades = sense.wades;

    if (sense.support != SupportKind::None)
        m_air_time = 0.f;
    else if (m_leap != Leap::Fall && (m_air_time += dt) >= g_footing->falls_after)
        m_leap = Leap::Fall;

    const auto pull = [wish](u32 one, u32 other) { return float(!!(wish & one)) - float(!!(wish & other)); };
    request.way.set(pull(mcRStrafe, mcLStrafe), 0.f, pull(mcFwd, mcBack));
    if (!rolls && !slides && (wish & mcAnyMove) && stick.magnitude > EPS)
        request.way.set(stick.x, 0.f, -stick.y);

    if (sense.support != SupportKind::None)
        Step(wish, sense, body, dt, request);
    if (rolls || slides)
    {
        m_ways = mcFwd;
        m_lean = 0;
        m_sprint = false;
    }
    return request;
}

// What the feet or the rungs allow. Off them the ways, the gait and the stance stay what they were.
void PlayerMovement::Step(u32 wish, const MoveSense& sense, StanceBody& body, float dt, Request& request)
{
    const bool ladder = m_mode == MoveMode::Ladder;
    if (Crouches() || (!ladder && (wish & mcCrouch)) || sense.lowered != Stance::Upright)
    {
        const Stance wanted = std::max(wish & mcAccel ? Stance::Low : Stance::Crouched, sense.lowered);
        if (wanted != m_stance && body.Take(wanted))
            m_stance = wanted;
    }

    m_jump_rest -= dt;
    if ((wish & mcJump) && sense.may_jump && !sense.aims && !m_jump_spent && m_leap != Leap::Jump && m_jump_rest <= 0.f)
    {
        m_leap = Leap::Jump;
        m_jump_spent = true;
        m_jump_rest = g_footing->jump_rest;
        request.jumps = true;
    }

    // He sprints straight on: the sideways steps of the last update keep him from it.
    const bool sprints = (wish & mcSprint) && sense.may_sprint && sense.may_run && !sense.aims && !m_lean &&
        !(m_ways & (mcLStrafe | mcRStrafe));
    m_ways = wish & mcAnyMove;
    m_slow = Crouches() ? m_stance == Stance::Low : !!(wish & mcAccel);
    // A sprint that is switched on outlasts a motion of the whole body: it is there again when he is on his feet, though the
    // keys be a little late or the crouch of a slide still held.
    if (!Crouches())
        m_resume_left = _max(m_resume_left - dt, 0.f);
    if ((in_mode(m_mode) & motion_modes) || ((m_ways & ~mcBack) && Crouches() && !(wish & mcCrouch) && !ladder))
        m_sprint = false;
    else if (!(m_ways & ~mcBack) || Crouches() || ladder || !isActorAccelerated(wish, sense.aims))
    {
        m_sprint = false;
        m_sprint_on &= m_resume_left > 0.f && !ladder;
    }
    else
    {
        m_sprint = sprints;
        m_resume_left = 0.f;
    }

    if (!m_ways)
        return;
    request.runs = sense.may_run && isActorAccelerated(Bits(), sense.aims);
    // Two keys that pull apart go nowhere.
    if (_abs(request.way.z) < EPS)
    {
        m_ways &= ~(mcFwd | mcBack);
        m_sprint = false;
    }
    if (_abs(request.way.x) < EPS)
        m_ways &= ~(mcLStrafe | mcRStrafe);
    request.paced = request.way.magnitude() > EPS;
}

u32 PlayerMovement::Settle(
    u32 wish, const MoveSense& sense, const MoveContact& contact, StanceBody& body, float dt)
{
    u32 news = Follow(sense);
    if (!(in_mode(m_mode) & walking_modes))
    {
        if (m_mode == MoveMode::Climb && Crouches() && body.Take(Stance::Upright))
            m_stance = Stance::Upright;
        RenewKeys(wish);
        return news;
    }

    if (contact.landed)
        m_jump_spent = true;
    RenewKeys(wish);
    if (m_crouch_spent)
        wish &= ~mcCrouch;
    const bool rolls = m_mode == MoveMode::Roll;
    if (rolls)
        wish = (wish & ~(mcJump | mcSprint | mcLookout)) | mcCrouch;
    else if (m_mode == MoveMode::Slide)
        wish = (wish & ~(mcSprint | mcLookout)) | mcCrouch | mcAccel;

    if (m_landing != Landing::None && (m_landing_left -= dt) <= 0.f)
        m_landing = Landing::None;
    if (contact.landed)
    {
        if (m_leap == Leap::Fall && contact.speed > g_footing->felt_landing)
        {
            m_landing = contact.hurts ? Landing::Hard : Landing::Soft;
            m_landing_left = contact.hurts ? g_footing->hard_landing : g_footing->soft_landing;
            news |= contact.hurts ? LandedHard : LandedSoft;
        }
        m_leap = Leap::None;
        m_air_time = 0.f; // the touch comes a step of the physics before the ground does
        m_jump_rest = g_footing->jump_rest;
    }
    // Set down on the ground, he has come to it without a touch.
    else if (sense.support != SupportKind::None && m_leap == Leap::Fall)
        m_leap = Leap::None;
    if (sense.support != SupportKind::None && m_leap == Leap::Jump && g_footing->jump_rest - m_jump_rest > g_footing->jump_takeoff)
    {
        m_leap = Leap::None;
        m_jump_rest = g_footing->jump_rest;
    }

    // Both ways at once is neither.
    const u32 lean = wish & mcLookout;
    m_lean = lean == mcLookout || m_leap != Leap::None || m_landing != Landing::None ? 0 : lean;

    // Whoever runs against a wall stands.
    if (contact.pace < g_footing->stands_below && m_leap == Leap::None)
        m_ways = 0;

    if (Crouches() && sense.lowered == Stance::Upright && (!(wish & mcCrouch) || m_mode == MoveMode::Ladder) &&
        body.Take(Stance::Upright))
        m_stance = Stance::Upright;
    if (!sense.may_run && isActorAccelerated(Bits(), sense.aims))
        m_slow = true;
    return news;
}
