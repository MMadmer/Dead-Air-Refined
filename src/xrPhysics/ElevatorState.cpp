#include "StdAfx.h"
#include "console_vars.h"
#include "ElevatorState.h"
#include "IClimableObject.h"
#include "PHCharacter.h"
#include "MathUtils.h"
#include "PHWorld.h"

#include "xrCore/Tuning.h"

namespace
{
// configs\engine\ladders.ltx
struct LadderClimb
{
    float gets_on, gets_off, lets_go, behind, over_again, over_longest, jump_over;
    float looks_at, looks_up, looks_down, foot_before, climbs_down, turns_away, jumps_aside;
    float jumped_way;
    u32 jumped_time;

    void Read(const Tuning::Section& in)
    {
        in(gets_on, "gets_on");
        in(gets_off, "gets_off");
        in(lets_go, "lets_go");
        in(behind, "behind");
        in(over_again, "over_again");
        in(over_longest, "over_longest");
        in(jump_over, "jump_over");
        in(looks_at, "looks_at", -1.f, 1.f);
        in(looks_up, "looks_up", -1.f, 1.f);
        in(looks_down, "looks_down", -1.f, 1.f);
        in(foot_before, "foot_before", 0.001f);
        in(climbs_down, "climbs_down");
        in(turns_away, "turns_away", 0.f, 1.f);
        in(jumps_aside, "jumps_aside", 0.f, 1.f);
        in(jumped_way, "jumped_way", 0.f);
        in(jumped_time, "jumped_time");
    }
};
const Tuning::Table<LadderClimb> g_ladder_climb{"engine_ladder_climb"};
} // namespace

CElevatorState::CElevatorState()
{
    m_state = clbNoLadder;
    m_character = nullptr;
}

void CElevatorState::TakeLadder(IClimableObject* ladder)
{
    if (m_ladder)
    {
        *m_place = m_next;
        if (m_next)
            m_next->m_place = m_place;
    }

    m_ladder = ladder;
    if (!ladder)
        return;

    m_place = &ladder->m_climbers;
    m_next = ladder->m_climbers;
    if (m_next)
        m_next->m_place = &m_next;
    ladder->m_climbers = this;
}

IClimableObject::~IClimableObject()
{
    while (m_climbers)
    {
        m_climbers->m_state = clbNoLadder;
        m_climbers->TakeLadder(nullptr);
    }
}

void CElevatorState::IsPut()
{
    Fvector d;
    if (m_ladder && m_ladder->DDToAxis(m_character, d) - m_character->FootRadius() > g_ladder_climb->lets_go)
        LetGo();
}

void CElevatorState::LetGo()
{
    SwitchState(clbNoLadder);
    m_state = clbNoLadder;
    TakeLadder(nullptr);
}

float CElevatorState::ClimbDirection()
{
    VERIFY(m_ladder && m_character);
    Fvector d;
    m_ladder->DToPlain(m_character, d);
    float dir = m_character->ControlAccel().dotproduct(d);
    if (dir > EPS_L)
        dir *= m_character->Frame().height(m_character->CamDir()) + g_ladder_climb->looks_up;
    return dir;
}

bool CElevatorState::LooksAlong(const Fvector& dir) const
{
    const BodyFrame& frame = m_character->Frame();
    const Fvector along = frame.flat(dir), look = frame.flat(m_character->CamDir());
    return along.dotproduct(look) >
        g_ladder_climb->looks_at * _sqrt(along.square_magnitude() * look.square_magnitude());
}

void CElevatorState::PhTune(float step)
{
    VERIFY(m_character && m_character->Exists() && m_character->IsEnabled());
    if (!m_ladder)
        return;

    // A scene forbids ladders: an actor already on one is taken off, or he would hang in the
    // ladder state until the scene ends.
    if (!g_da_actor_allow_ladder && m_character->RestrictionType() == rtActor)
    {
        if (m_state != clbNoLadder)
            UpdateDepart();
        else
        {
            m_state = clbNoLadder;
            TakeLadder(nullptr);
        }
        return;
    }

    switch (m_state)
    {
    case clbNone: UpdateStNone(); break;
    case clbNearUp: UpdateStNearUp(step); break;
    case clbNearDown: UpdateStNearDown(); break;
    case clbClimbingUp: UpdateStClimbingUp(); break;
    case clbClimbingDown: UpdateStClimbingDown(); break;
    case clbGettingOver: UpdateStGettingOver(step); break;
    case clbDepart: UpdateDepart(); break;
    case clbNoLadder: TakeLadder(nullptr); break;
    default: break;
    }
}

void CElevatorState::SetElevator(IClimableObject* climable)
{
    Fvector d;
    float dist = climable->DDToAxis(m_character, d);
    if (m_ladder == climable || GettingOver() || dist > g_ladder_climb->lets_go)
        return;
    if (m_ladder && m_ladder->DDToAxis(m_character, d) < dist)
        return;
    SwitchState(clbNone);
    TakeLadder(climable);
}
void CElevatorState::SetCharacter(CPHCharacter* character)
{
    m_character = character;
    SwitchState(clbNoLadder);
}
void CElevatorState::SwitchState(Estate new_state)
{
    if (!StateSwitchInertion(new_state))
        return;
    VERIFY(m_character);
    m_start_time = ph_world->Times().dwTimeGlobal;
    m_character->GetFootCenter(m_start_position);
    m_state = new_state;
}
void CElevatorState::UpdateStNone()
{
    VERIFY(m_ladder && m_character);
    Fvector d;
    m_ladder->DToPlain(m_character, d);
    if (m_ladder->BeforeLadder(m_character) && m_ladder->InTouch(m_character) &&
        LooksAlong(d))
    {
        if (ClimbDirection() > 0.f)
        {
            SwitchState(clbClimbingUp);
        }
        else
        {
            SwitchState(clbClimbingDown);
        }
    }
    else
    {
        Fvector temp;
        float d_to_lower = m_ladder->DDLowerP(m_character, temp), d_to_upper = m_ladder->DDUpperP(m_character, temp);
        if (d_to_lower < d_to_upper)
        {
            if (g_ladder_climb->gets_on + m_character->FootRadius() > d_to_lower)
                SwitchState(clbNearDown);
        }
        else
        {
            if (g_ladder_climb->gets_on + m_character->FootRadius() > d_to_upper)
                SwitchState(clbNearUp);
        }
    }
}

void CElevatorState::UpdateStNearUp(float step)
{
    VERIFY(m_ladder && m_character);
    Fvector d;

    if (m_ladder->InTouch(m_character) &&
        m_character->Frame().height(m_character->CamDir()) < -g_ladder_climb->looks_down &&
        m_ladder->DDToPlain(m_character, d) > m_character->FootRadius() / g_ladder_climb->foot_before &&
        m_ladder->BeforeLadder(m_character, g_ladder_climb->climbs_down))
        SwitchState(clbClimbingDown);
    else if (m_ladder->InTouch(m_character) && m_ladder->BeforeLadder(m_character) &&
        m_character->ControlAccel().dotproduct(m_ladder->Norm()) < 0.f &&
        (m_over_asked += step) > g_ladder_climb->over_again && GetsOver())
        SwitchState(clbGettingOver);
    float dist = m_ladder->DDUpperP(m_character, d);
    if (dist - m_character->FootRadius() > g_ladder_climb->lets_go)
        SwitchState((clbNoLadder));
}

void CElevatorState::UpdateStNearDown()
{
    VERIFY(m_ladder && m_character);
    Fvector d;
    const float dist = m_ladder->DDLowerP(m_character, d);
    // Off its middle the foot of the ladder is aside of him: what he looks at is the ladder.
    m_ladder->DToPlain(m_character, d);
    if (m_ladder->InTouch(m_character) && LooksAlong(d) && ClimbDirection() > 0.f && m_ladder->BeforeLadder(m_character))
        SwitchState(clbClimbingUp);
    if (dist - m_character->FootRadius() > g_ladder_climb->lets_go)
        SwitchState((clbNoLadder));
}

void CElevatorState::UpdateStClimbingDown()
{
    VERIFY(m_ladder && m_character);
    Fvector d;

    if (ClimbDirection() > 0.f && m_ladder->BeforeLadder(m_character))
        SwitchState(clbClimbingUp);
    float to_ax = m_ladder->DDToAxis(m_character, d);
    Fvector ca;
    ca.set(m_character->ControlAccel());
    float control_a = to_mag_and_dir(ca);
    if (!fis_zero(to_ax) && !fis_zero(control_a) &&
        abs(-ca.dotproduct(Fvector(m_ladder->Norm()).normalize())) < g_ladder_climb->turns_away)
        SwitchState(clbDepart);
    if (m_ladder->AxDistToLowerP(m_character) - m_character->FootRadius() < g_ladder_climb->gets_off)
        SwitchState(clbNearDown);
    UpdateClimbingCommon(d, to_ax, control_a);

    if (m_ladder->AxDistToUpperP(m_character) < -m_character->FootRadius())
        SwitchState(clbNoLadder);

    Fvector vel;
    m_character->GetVelocity(vel);
    if (m_character->Frame().height(vel) > EPS_S)
        m_character->ApplyForce(m_character->Frame().up, -m_character->Mass() * ph_world->Gravity());
}

void CElevatorState::UpdateStClimbingUp()
{
    VERIFY(m_ladder && m_character);
    Fvector d;

    if (ClimbDirection() < 0.f && m_ladder->BeforeLadder(m_character))
        SwitchState(clbClimbingDown);
    float to_ax = m_ladder->DDToAxis(m_character, d);
    Fvector ca;
    ca.set(m_character->ControlAccel());
    float control_a = to_mag_and_dir(ca);
    if (!fis_zero(to_ax) && !fis_zero(control_a) &&
        abs(-ca.dotproduct(Fvector(m_ladder->Norm()).normalize())) < g_ladder_climb->turns_away)
        SwitchState(clbDepart);
    if (m_ladder->AxDistToUpperP(m_character) + m_character->FootRadius() < g_ladder_climb->gets_off)
        SwitchState(GetsOver() ? clbGettingOver : clbNearUp);

    UpdateClimbingCommon(d, to_ax, control_a);
}

auto CElevatorState::FindWayOver(float below) const -> std::optional<Over>
{
    Fvector norm, axis;
    m_ladder->DDAxis(axis);
    const float width = m_ladder->DDNorm(norm);
    const Fvector ahead = m_character->Frame().flat(norm).normalize_safe().invert();
    const float radius = m_character->FootRadius();
    const auto over = m_character->FindWayOver(Fvector().mad(m_character->Frame().position, axis, below),
        Fvector().mul(ahead, 2.f * (width + radius)), radius + g_ladder_climb->behind);
    if (!over)
        return std::nullopt;
    return Over{.ahead = ahead, .rise = over->rise, .way = over->ahead, .height = over->height};
}

bool CElevatorState::GetsOver()
{
    m_over_asked = 0.f;
    const auto over = FindWayOver(0.f);
    if (over)
        m_over = *over;
    return bool(over);
}

bool CElevatorState::LeadsOver() const
{
    if (!ClimbingState() || GettingOver())
        return GettingOver();
    const float below = m_ladder->AxDistToUpperP(m_character) + m_character->FootRadius();
    return below < g_ladder_climb->jump_over && LooksAlong(Fvector().invert(m_ladder->Norm())) &&
        FindWayOver(std::max(below, 0.f));
}

float CElevatorState::Headroom() const { return GettingOver() ? m_over.height : 0.f; }

void CElevatorState::UpdateStGettingOver(float step)
{
    VERIFY(m_ladder && m_character);
    const Fvector& wants = m_character->ControlAccel();
    if (fis_zero(wants.square_magnitude()))
        return;
    if (ClimbDirection() < 0.f && m_ladder->BeforeLadder(m_character))
    {
        SwitchState(clbClimbingDown);
        return;
    }
    Fvector gone;
    m_character->GetFootCenter(gone);
    gone.sub(m_start_position);
    const float ahead = gone.dotproduct(m_over.ahead);
    if (ahead > m_over.way - EPS_L || (m_over.time += step) > g_ladder_climb->over_longest ||
        wants.dotproduct(m_over.ahead) <= 0.f)
        SwitchState(clbNoLadder);
}
void CElevatorState::UpdateClimbingCommon(const Fvector& d_to_ax, float to_ax, float control_a)
{
    VERIFY(m_ladder && m_character);
    if (to_ax - m_character->FootRadius() > g_ladder_climb->lets_go)
        SwitchState((clbNoLadder));
    if (fis_zero(control_a) && d_to_ax.dotproduct(m_ladder->Norm()) < 0.f)
        m_character->ApplyForce(d_to_ax, m_character->Mass() * ph_world->Gravity());
}
bool CElevatorState::GetControlDir(Fvector& dir)
{
    bool ret = true;
    VERIFY(m_ladder && m_character);
    Fvector d;
    float dist;
    switch (m_state)
    {
    case clbDepart:
    case clbNoLadder:
    case clbNone: break;
    case clbGettingOver:
    {
        const BodyFrame& frame = m_character->Frame();
        m_character->GetFootCenter(d);
        if (m_character->Height() > m_over.height + EPS_L)
            dir = {};
        else
            dir = frame.height(d.sub(m_start_position)) < m_over.rise ? frame.up : m_over.ahead;
        break;
    }
    case clbNearUp:
        dist = m_ladder->DDUpperP(m_character, d);
        if (LooksAlong(d) && !fis_zero(dist, EPS_L) &&
            m_character->ControlAccel().dotproduct(d) > 0.f)
            dir.set(d);
        break;
    case clbNearDown:
        dist = m_ladder->DDLowerP(m_character, d);
        if (LooksAlong(d) && !fis_zero(dist, EPS_L) &&
            m_character->ControlAccel().dotproduct(d) > 0.f)
            dir.set(d);
        break;
    case clbClimbingUp:
        m_ladder->DDAxis(dir);
        m_ladder->DDToAxis(m_character, d);
        dir.add(d);
        dir.normalize();
        break;
    case clbClimbingDown:
        m_ladder->DDToAxis(m_character, d);
        if (m_ladder->BeforeLadder(m_character) || d.dotproduct(dir) > 0.f)
        {
            m_ladder->DDAxis(dir);
            dir.invert();
            dir.add(d);
            dir.normalize();
        }
        else
        {
            ret = false;
        }
        break;
    default: break;
    }
    return ret;
}

void CElevatorState::UpdateDepart()
{
    VERIFY(m_ladder && m_character);
    Fvector temp;
    float d_to_lower = m_ladder->DDLowerP(m_character, temp), d_to_upper = m_ladder->DDUpperP(m_character, temp);
    if (d_to_lower < d_to_upper)
    {
        if (g_ladder_climb->gets_on + m_character->FootRadius() > d_to_lower)
            SwitchState(clbNearDown);
    }
    else
    {
        if (g_ladder_climb->gets_on + m_character->FootRadius() > d_to_upper)
            SwitchState(clbNearUp);
    }

    SwitchState(clbNoLadder);
}

void CElevatorState::Depart()
{
    VERIFY(m_character);
    if (m_ladder && ClimbingState())
        SwitchState(clbDepart);
}
void CElevatorState::GetLeaderNormal(Fvector& dir) const
{
    if (!m_ladder)
        return;
    VERIFY(m_ladder && m_character);
    m_ladder->DDNorm(dir);
}

void CElevatorState::GetJumpDir(const Fvector& accel, Fvector& dir)
{
    VERIFY(m_ladder && m_character);
    Fvector norm, side;
    m_ladder->DDNorm(norm);
    m_ladder->DDSide(side);
    Fvector ac;
    ac.set(accel).normalize_safe();
    float side_component = ac.dotproduct(side);
    dir.set(norm);
    if (_abs(side_component) > g_ladder_climb->jumps_aside)
    {
        if (side_component < 0.f)
            side.invert();
        dir.add(side);
        dir.normalize_safe();
    }
}

void CElevatorState::Deactivate()
{
    SwitchState(clbNoLadder);
    m_state = clbNoLadder;
    TakeLadder(nullptr);
    m_character = nullptr;
}

bool CElevatorState::StateSwitchInertion(Estate new_state) const
{
    // Who has jumped off is not taken by the ladder again at once.
    const bool leaves = m_state == clbDepart && new_state == clbNoLadder;
    Fvector p;
    m_character->GetFootCenter(p);
    return p.distance_to(m_start_position) > (leaves ? g_ladder_climb->jumped_way : 0.f) ||
        ph_world->Times().dwTimeGlobal - m_start_time > (leaves ? g_ladder_climb->jumped_time : 0);
}

bool CElevatorState::UpdateMaterial(u16& materil_idx) const
{
    if (!ClimbingState())
        return false;
    VERIFY(m_ladder);
    materil_idx = m_ladder->Material();
    return true;
}
