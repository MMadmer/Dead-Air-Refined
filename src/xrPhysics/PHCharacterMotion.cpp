// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a character goes: a step of the world as it is for one.
#include "StdAfx.h"
#include "PHCharacter.h"

#include "IPhysicsShellHolder.h"
#include "PHWorld.h"
#include "phvalide.h"
#include "Solver/SolverWalker.h"
#include "Solver/SolverWorld.h"

namespace
{
// configs\engine\on_feet.ltx
struct OnFeetGoing
{
    float pull, loose_pull, ladder_pull, climb_pull;
    float rising, rising_ahead;
    Fvector2 rising_foot; // radii of the foot along the way and across it
    float side_brake, down_pull, least_will, into_surface, most_change, player_lift;
    float falls_way, falls_height, thrown;

    void Read(const Tuning::Section& in)
    {
        in(pull, "pull", 0.f);
        in(loose_pull, "loose_pull", 0.f);
        in(ladder_pull, "ladder_pull", 0.f);
        in(climb_pull, "climb_pull", 0.f);
        in(rising, "rising");
        in(rising_ahead, "rising_ahead");
        in(rising_foot, "rising_foot");
        in(side_brake, "side_brake", 0.f);
        in(down_pull, "down_pull", 0.f);
        in(least_will, "least_will", 0.f);
        in(into_surface, "into_surface", 0.f, 1.f);
        in(most_change, "most_change", 0.f);
        in(player_lift, "player_lift", 0.f);
        in(falls_way, "falls_way", 0.f);
        in(falls_height, "falls_height", 0.f);
        in(thrown, "thrown", 0.f);
    }
};
const Tuning::Table<OnFeetGoing> g_on_feet_going{"engine_on_feet_going"};

constexpr float place_noise = 2.0e-4f; // of a place far from the middle of the world
} // namespace

void CPHCharacter::Tune()
{
    if (m_look)
    {
        m_look = false;
        LookAround();
    }
    if (m_clings || !Upright())
        Cling();

    m_from = m_frame.position;
    m_ladder.PhTune(fixed_step);
    SlowDown();
    UpdateSupport();
    Decide();
    AddControl();
}

void CPHCharacter::Go()
{
    const Fvector weight = Weight();
    Fvector velocity = m_frame.velocity;
    velocity.mad(m_force, fixed_step / m_mass);
    m_force = {};
    m_may_sleep = m_may_sleep && !m_control && Borne(velocity).magnitude() < g_on_feet->asleep;
    velocity.add(weight);
    m_wish = Limited(velocity);
    Hold(velocity);
    m_frame.velocity = Limited(velocity);
    Carry(weight);
}

void CPHCharacter::Arrive()
{
    // What it met among the bodies has moved the one the solver knows it by.
    Fvector velocity = Bodies().velocity(m_presence);
    Fvector by = Fvector().sub(Bodies().place(m_presence).c, m_frame.position);
    if (!_valid(velocity) || !_valid(by))
    {
        velocity = m_safe_velocity;
        by = {};
    }
    if (const Fvector way = Fvector().mul(velocity, fixed_step); by.similar(way, place_noise))
        by = way;
    by.add(m_out).add(std::exchange(m_aside, {}));

    if (m_contacts.rules.ghost)
        m_walker->stand(Fvector().add(m_frame.position, by), m_frame.up);
    else if (m_walker->walk({.by = by, .velocity = velocity, .wish = m_wish, .step = StepHeight(),
                 .free_step = std::max(g_on_feet_steps->highest_loose, m_radius), .reach = HoldsOn() ? m_radius : 0.f}))
    {
        // It is seen to rise by its own speed, not at once; and what it stands on has taken its weight.
        const float rise = m_frame.height(Fvector().sub(m_walker->place(), m_frame.position).sub(by));
        m_lag = std::min(m_lag + std::max(rise, 0.f), g_on_feet_steps->highest);
        velocity.mad(m_frame.up, std::max(-m_frame.height(velocity), 0.f));
    }
    m_frame.position = m_walker->place();
    m_frame.velocity = velocity;
    Center();

    const bool goes_on = EndStep();
    Carry({});
    if (!goes_on)
    {
        Disable();
        return;
    }
    m_shown[0] = m_shown[1];
    const float climb = std::max(g_on_feet_steps->shown_climb, m_frame.flat(velocity).magnitude());
    m_lag = std::max(0.f, m_lag - climb * fixed_step);
    m_shown[1].mad(m_frame.position, m_frame.up, -m_lag);
    FindContacts();
    m_look = false;
}

Fvector CPHCharacter::Weight() const
{
    if (m_bearers.any() || m_ladder.ClimbingState())
        return {};
    // Without a surface to hold on to it falls like the rest of the world.
    const Fvector up = m_clings && m_let_go <= 0.f ? m_frame.up : Fvector{0.f, 1.f, 0.f};
    return Fvector().mul(up, -ph_world->Gravity() * fixed_step);
}

// It goes along with what it stands on. What it has just come down upon stops its fall by the contact, and still ground
// leaves it the velocity it has brought.
void CPHCharacter::UpdateSupport()
{
    if (m_ladder.ClimbingState())
        m_support = {};
    else if (m_ground_found && (m_ground.body == nobody || m_frame.height(m_ground_normal) > g_on_feet_slopes->firm))
    {
        if (m_ground.body != nobody)
        {
            const Fvector change = Fvector().sub(m_ground.velocity, m_support.velocity);
            m_frame.velocity.add(m_ground.body == m_support.body ? change : m_frame.flat(change));
        }
        m_support = m_ground;
    }
    else
        m_support = {.velocity = m_frame.flat(m_support.velocity)};

    const SPHContactOwner* const bearer =
        m_support.body == nobody ? nullptr : static_cast<const SPHContactOwner*>(Bodies().owner(m_support.body));
    m_frame.support = m_ladder.ClimbingState() || (m_clings && m_ground_found) ? SupportKind::Surface :
        m_ground_found                                                         ? SupportKind::Ground :
                                                                                 SupportKind::None;
    m_frame.support_object = bearer && bearer->holder ? bearer->holder->ObjectID() : u16(-1);
    GroundNormal(m_frame.support_normal);
    m_frame.support_velocity = m_support.velocity;

    // Where it has left the ground goes along too.
    m_depart_position.mad(m_support.velocity, fixed_step);
    m_jump_position.mad(m_support.velocity, fixed_step);
}

void CPHCharacter::Decide()
{
    const bool climbs = m_ladder.ClimbingState();
    const float slope = m_frame.height(m_ground_normal);
    const bool good_ground = m_ground_found && slope > g_on_feet_slopes->firm;

    m_control = m_acceleration.magnitude() > g_on_feet_going->least_will;
    const bool departs = m_was_contact && !m_contact, meets = !m_was_contact && m_contact;
    m_on_ground = m_ground_found || meets;
    m_met_control |= m_lost_control && climbs;
    if (climbs)
    {
        m_friction = 1.f;
        if (m_was_control && !m_control)
            m_frame.velocity = m_support.velocity;
    }

    if (departs)
        m_depart_position = m_frame.position;
    if (climbs || (m_on_ground && slope > g_on_feet_slopes->lands) ||
        fis_zero(Borne(m_frame.velocity).square_magnitude()))
        m_lost_control = false;
    if (good_ground || (climbs && m_wall_found))
        m_jumping = false;
    if (!m_on_ground && !climbs)
    {
        const Fvector left = Fvector().sub(m_frame.position, m_depart_position);
        if (left.square_magnitude() > _sqr(g_on_feet_going->falls_way) &&
            _abs(m_frame.height(left)) > g_on_feet_going->falls_height)
            m_lost_control = true;
    }

    if (std::exchange(m_jump, false))
    {
        m_lost_control = m_jumping = true;
        m_frame.velocity.add(m_support.velocity, m_jump_velocity);
        m_jump_position = m_frame.position;
        m_ladder.Depart();
    }
    m_lost_ground = m_lost_control || !(good_ground || m_ladder.ClimbingState());
}

// Led into the wall or the ceiling it holds on to, it goes on the way it looks.
Fvector CPHCharacter::Will() const
{
    const Fvector along = m_frame.flat(m_acceleration);
    if (const float will = m_acceleration.magnitude();
        HoldsOn() && m_frame.height(m_acceleration) < 0.f &&
        along.magnitude() < g_on_feet_going->into_surface * will)
        return Fvector().mul(m_frame.forward, will);
    return along;
}

// The force of its legs, along what it stands on; in the air, what its owner allows it there.
Fvector CPHCharacter::ControlForce()
{
    if (m_lost_control)
        return Fvector().mul(m_acceleration, m_mass * m_air_control);

    const OnFeetGoing& going = *g_on_feet_going;
    Fvector way = Will();
    if (m_ladder.Active())
    {
        if (m_ladder.NearState())
            m_ladder.GetControlDir(way);
        if (Fvector climb{}; m_ladder.ClimbingState() && m_ladder.GetControlDir(climb))
            return climb.mul(m_friction * m_mass * going.pull * going.ladder_pull);
    }

    float force = m_friction * m_mass * going.pull;
    if (m_ground_found && m_frame.height(m_ground_normal) > g_on_feet_slopes->climbs)
    {
        if (GroundRises(way))
            force *= going.climb_pull;
        way.crossproduct(Fvector().crossproduct(m_frame.up, way), m_ground_normal);
    }
    else
        force *= going.loose_pull;
    return way.normalize_safe().mul(force);
}

// Before its foot or beside it. On a slippery slope it has nothing to push against.
bool CPHCharacter::GroundRises(const Fvector& way) const
{
    if (Slips())
        return false;
    const OnFeetGoing& going = *g_on_feet_going;
    const float half_length = going.rising_foot.x, half_width = going.rising_foot.y;
    const Fvector grade = Fvector().mul(m_frame.flat(m_ground_normal), -1.f / m_frame.height(m_ground_normal));
    const Fvector goes = Fvector().normalize_safe(way);
    const float rise = grade.dotproduct(goes), across = Fvector().mad(grade, goes, -rise).magnitude();
    return rise * (going.rising_ahead + m_radius * (rise > 0.f ? half_length : -half_length)) +
        across * m_radius * half_width >
        going.rising;
}

bool CPHCharacter::Slips() const
{
    return IsActor() && m_slide_material != GAMEMTL_NONE_IDX && LastMaterialIDX() == m_slide_material;
}

void CPHCharacter::AddControl()
{
    const Fvector velocity = Borne(m_frame.velocity);
    if (m_control && m_ladder.GettingOver())
    {
        m_ladder.GetControlDir(m_frame.velocity);
        m_frame.velocity.mul(m_max_velocity / phTimefactor);
        return;
    }
    if (m_control)
    {
        const Fvector force = ControlForce();
        m_force.add(force);
        if (!m_lost_control)
        {
            const Fvector side = Fvector().crossproduct(force, m_frame.up).normalize_safe();
            m_force.mad(side, -side.dotproduct(velocity) * g_on_feet_going->side_brake * m_friction);
            if (!m_contact)
                m_force.mad(m_frame.up, -m_mass * g_on_feet_going->down_pull);
        }
        if (!IsActor())
            if (const Fvector ahead = Will(); ahead.square_magnitude() > EPS_S)
                m_frame.forward.normalize(ahead);
    }
    if (m_jumping)
        AddJumpControl(velocity);

    if (const float force = m_force.magnitude(), most = g_on_feet_going->most_change / fixed_step * m_mass;
        force > most)
        m_force.mul(most / force);
    if (IsActor() && m_lost_control && !m_external_impulse)
        m_force.mad(m_frame.up, -std::max(m_frame.height(m_force) - g_on_feet_going->player_lift, 0.f));
}

void CPHCharacter::AddJumpControl(const Fvector& velocity)
{
    const Fvector will = Will(), goes = m_frame.flat(velocity);
    const float strength = will.magnitude();
    if (strength <= 0.f)
        return;
    const OnFeetJump& jump = *g_on_feet_jump;
    const float share = IsActor() && m_lost_control ? jump.player_share * m_air_control : 1.f;
    if (Fvector().sub(m_frame.position, m_jump_position).dotproduct(will) / strength < jump.helped_way)
        m_force.mad(will, jump.pull / strength * share);
    const float along = will.dotproduct(goes), speed = goes.square_magnitude();
    if (along < 0.f && speed > 0.f)
        m_force.mad(goes, jump.brake * share / speed / strength * along);
}

float CPHCharacter::StepHeight() const
{
    const bool climbs =
        m_control && m_contact && !m_lost_control && !JumpState() && !m_ladder.ClimbingState() && !Slips();
    if (!climbs)
        return 0.f;
    const OnFeetSteps& steps = *g_on_feet_steps;
    return std::clamp(steps.room - 2.f * m_radius, std::max(steps.highest_loose, m_radius), steps.highest);
}

// While it goes by its own will it is no faster than that. A blow or a throw may carry it on.
Fvector CPHCharacter::Limited(const Fvector& velocity) const
{
    const Fvector goes = Borne(velocity);
    const float speed = goes.magnitude();
    float most = m_control && !m_lost_control ? m_max_velocity / phTimefactor : g_free_bodies->fastest;
    if (m_external_impulse && speed > 0.f)
    {
        float thrown = m_impulse.dotproduct(goes) * g_on_feet_going->thrown / fixed_step;
        if (const float will = m_acceleration.magnitude(); will * will > EPS_L)
            if (const float along = goes.dotproduct(m_acceleration) / speed / will;
                along * thrown > most && !fis_zero(along))
                thrown = most / along;
        most = std::max(most, thrown);
    }
    if (speed <= most)
        return velocity;
    if (fis_zero(most))
        return m_support.velocity;

    const float share = most / speed, rise = m_frame.height(goes);
    Fvector slower = Fvector().mul(goes, share);
    if (m_lost_ground && rise < 0.f && rise > -g_free_bodies->fastest)
        slower.mad(m_frame.up, rise * (1.f - share)); // its fall is its own
    return slower.add(m_support.velocity);
}

bool CPHCharacter::EndStep()
{
    m_frame.velocity = Limited(m_frame.velocity);
    m_safe_position = m_frame.position;
    m_safe_velocity = m_frame.velocity;
    const Fvector velocity = Borne(m_frame.velocity);

    const bool stands = m_contact && !m_control && !m_lost_ground;
    const bool rests = stands && m_rest.update(m_frame.matrix(), velocity, {});
    // Among free bodies it comes to rest as one of them: by their measure, and when all of them do.
    const bool asleep = m_may_sleep && !Bodies().awake(m_presence);
    m_may_sleep = stands && !m_met.empty();
    bool goes_on = !asleep && (!rests || m_may_sleep);
    if (ph_world->StepsNum() > m_impulse_end)
    {
        m_external_impulse = false;
        m_impulse_end = u64(-1);
        m_impulse = {};
        m_frame.velocity = m_support.velocity;
    }

    m_was_contact = m_contact;
    m_was_control = m_control;
    ForgetContacts();

    const Fvector left = Borne(m_frame.velocity);
    m_force.mad(left, -std::min(left.magnitude() * g_free_bodies->air, m_mass / fixed_step));

    if (IsLed())
    {
        goes_on = false;
        m_frame.position = m_from;
        Center();
        m_walker->stand(m_from, m_frame.up);
    }
    m_last_move.sub(m_frame.position, m_from).mul(1.f / fixed_step).sub(m_support.velocity);
    return goes_on && !PhOutOfBoundaries(m_frame.position);
}
