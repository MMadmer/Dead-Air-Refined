// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/PlayerCommand.h"

#include "base/actor_defs.h"
#include "Common/world/ControlIntent.h"
#include "xrEngine/Accessibility.h"

using namespace ACTOR_DEFS;

namespace
{
struct BodyKey
{
    EGameActions action;
    u32 wish;
};

constexpr BodyKey body_keys[]{
    {kACCEL, mcAccel},
    {kFWD, mcFwd},
    {kBACK, mcBack},
    {kL_STRAFE, mcLStrafe},
    {kR_STRAFE, mcRStrafe},
    {kL_LOOKOUT, mcLLookout},
    {kR_LOOKOUT, mcRLookout},
};

struct SeatKey
{
    EGameActions action;
    u32 meaning;
};

constexpr SeatKey seat_keys[]{
    {kWPN_FIRE, ControlIntent::Fire},
    {kWPN_FUNC, ControlIntent::AltFire},
    {kWPN_ZOOM, ControlIntent::Zoom},
    {kWPN_RELOAD, ControlIntent::Reload},
    {kJUMP, ControlIntent::Handbrake | ControlIntent::Jump},
    {kENGINE, ControlIntent::Engine},
    {kDETECTOR, ControlIntent::Engine},
    {kTORCH, ControlIntent::Lights},
    {kACCEL, ControlIntent::GearUp},
    {kCROUCH, ControlIntent::GearDown | ControlIntent::Crouch},
    {kSPRINT_TOGGLE, ControlIntent::Sprint},
    {kVEHICLE_CAMERA, ControlIntent::Camera},
    {kVEHICLE_NEXT_SEAT, ControlIntent::NextSeat},
};

constexpr EGameActions seat_views[]{kCAM_1, kCAM_2, kCAM_3};

// A stick that steers is a pedal only once it is clearly pushed forward or pulled back.
constexpr float stick_pedal = 0.35f;
} // namespace

void PlayerCommand::Press(EGameActions action, float depth)
{
    if (!Known(action))
        return;
    m_down[action] = depth;
    m_asked[action] = depth;
    m_pressed.set(action);

    if (action == kL_LOOKOUT || action == kR_LOOKOUT)
        m_leans = m_leans == action || !g_accessibility.lean_toggle ? kNOTBINDED : action;
    else if (action == kAUTO_WALK)
        m_walks = !m_walks;
    else if (action == kFWD || action == kBACK)
        m_walks = false;
}

void PlayerCommand::Hold(EGameActions action, float depth)
{
    if (!Known(action))
        return;
    m_asked[action] = depth;
    if (m_down[action] > 0.f)
        m_down[action] = depth;
}

void PlayerCommand::Walk(const ControllerAxisState& stick)
{
    m_stick = stick;
    if (stick.magnitude > EPS)
        m_walks = false;
}

void PlayerCommand::Release(EGameActions action)
{
    if (!Known(action))
        return;
    m_down[action] = 0.f;
    m_released.set(action);
}

float PlayerCommand::Depth(EGameActions action) const
{
    return Known(action) ? std::max(m_down[action], m_asked[action]) : 0.f;
}

u32 PlayerCommand::BodyWish(u32 state, bool crouch_is_held) const
{
    u32 wish = 0;
    for (const auto& [action, bit] : body_keys)
    {
        const bool leans = action == kL_LOOKOUT || action == kR_LOOKOUT;
        if (leans && g_accessibility.lean_toggle ? m_leans == action : Asked(action))
            wish |= bit;
    }
    if (m_walks)
        wish |= mcFwd;
    if (crouch_is_held && Asked(kCROUCH))
        wish |= mcCrouch;
    if (Down(kJUMP))
        wish |= mcJump;

    // A stick walks any way and at any speed. The keys' eight ways are for the animations: a way counts once it is a
    // real part of where the stick points.
    if (m_stick.magnitude > EPS)
    {
        const float part = m_stick.magnitude * 0.3827f; // sin 22.5
        if (_abs(m_stick.x) > part)
            wish |= m_stick.x > 0.f ? mcRStrafe : mcLStrafe;
        if (_abs(m_stick.y) > part)
            wish |= m_stick.y > 0.f ? mcBack : mcFwd;

        // Half way out the walk becomes a run. In a crouch the same key means a lower crouch, which the stick has no
        // say in.
        if (m_stick.magnitude < 0.5f && !((state | wish) & (mcCrouch | mcSprint)))
            wish |= mcAccel;
    }
    return wish;
}

ControlIntent PlayerCommand::Intent() const
{
    ControlIntent intent;
    intent.move.set(clampr(Depth(kR_STRAFE) - Depth(kL_STRAFE) + m_stick.x, -1.f, 1.f),
        clampr(Depth(kFWD) - Depth(kBACK) - m_stick.y, -1.f, 1.f));
    intent.steer = intent.move.x;
    intent.throttle = std::max(Depth(kFWD), -m_stick.y > stick_pedal ? -m_stick.y : 0.f);
    intent.brake = std::max(Depth(kBACK), m_stick.y > stick_pedal ? m_stick.y : 0.f);

    intent.look = m_look;
    intent.turn.set(Depth(kRIGHT) - Depth(kLEFT), Depth(kDOWN) - Depth(kUP));
    intent.zoom = Depth(kCAM_ZOOM_IN) - Depth(kCAM_ZOOM_OUT);
    for (u8 i = 0; i < std::size(seat_views); ++i)
    {
        if (Pressed(seat_views[i]))
            intent.view = i + 1;
    }

    for (const auto& [action, meaning] : seat_keys)
    {
        if (Down(action))
            intent.held |= meaning;
        if (m_pressed[action])
            intent.pressed |= meaning;
        if (m_released[action])
            intent.released |= meaning;
    }
    return intent;
}

void PlayerCommand::Answered()
{
    m_asked.fill(0.f);
    m_pressed.reset();
    m_released.reset();
    m_stick = {};
    m_look.set(0.f, 0.f);
}
