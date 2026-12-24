// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "drives/hover_drive.h"
#include "CharacterPhysicsSupport.h"
#include "CustomMonster.h"
#include "PHMovementControl.h"
#include "ai/monsters/ai_monster_utils.h"
#include "detail_path_manager.h"
#include "movement_manager.h"
#include "xrNav/Path.h"

namespace
{
constexpr float height_at_first = 0.3f; // m
}

void HoverDrive::load(pcstr section)
{
    m_change_speed = pSettings->read_if_exists<float>(section, "Height_Change_Velocity", 0.5f);
    m_change_min_time = pSettings->read_if_exists<u32>(section, "Height_Change_Min_Time", 3000);
    m_change_max_time = pSettings->read_if_exists<u32>(section, "Height_Change_Max_Time", 10000);
    m_lowest = pSettings->read_if_exists<float>(section, "Height_Min", 0.4f);
    m_highest = pSettings->read_if_exists<float>(section, "Height_Max", 2.f);
}

void HoverDrive::reinit()
{
    rise_from_here();
    m_height_ahead = height_at_first;
    sink();
}

void HoverDrive::leave_physics()
{
    CPHMovementControl& control = *body.character_physics_support()->movement();
    if (control.CharacterExist())
        control.DestroyCharacter();
}

void HoverDrive::rise_from_here()
{
    m_ground = body.Position();
    m_velocity = {};
    m_height = 0.f;
    m_next_change = 0;
}

void HoverDrive::enter()
{
    rise_from_here();
    leave_physics();
}

void HoverDrive::leave() { body.Position() = m_ground; }

void HoverDrive::sink()
{
    m_height = height_at_first;
    m_next_change = 0;
}

Fvector HoverDrive::follow(float dt)
{
    const Fvector before = place();
    go(dt);
    const Fvector now = place();
    if (dt >= EPS)
    {
        m_velocity.sub(now, before).div(dt);
        change_height(dt);
    }
    return now;
}

void HoverDrive::go(float dt)
{
    CMovementManager& way = body.movement();
    CDetailPathManager& line = way.detail();
    if (way.crosses())
    {
        if (dt < EPS)
            return;
        if (const std::optional<CMovementManager::Crossed> led = way.cross(dt))
        {
            m_ground = led->place;
            m_height = 0.f;
        }
        return;
    }

    const float desirable_speed = way.old_desirable_speed();
    if (!way.enabled() || way.path_completed() || line.path().empty() || line.completed(m_ground, true) ||
        line.curr_travel_point_index() >= line.path().size() - 1 || fis_zero(desirable_speed))
    {
        way.set_speed(0.f);
        return;
    }

    if (dt < EPS)
        return;

    const float desirable_dist = desirable_speed * dt;
    const u32 previous_point = line.curr_travel_point_index();
    const Nav::Step step = Nav::advance(line.path(), m_ground, line.passed_point(), desirable_dist);
    if (previous_point != line.curr_travel_point_index())
        way.on_travel_point_change(previous_point);

    if (step.length < EPS_L)
    {
        line.passed_point() = line.path().size() - 1;
        way.set_speed(0.f);
        return;
    }

    const Fvector motion = step.motion();
    m_ground.add(step.position, motion);
    const float real_dist = motion.magnitude() + desirable_dist - step.rest;
    way.set_speed(0.5f * desirable_speed + 0.5f * (real_dist / dt));
}

void HoverDrive::change_height(float dt)
{
    const u32 now = Device.dwTimeGlobal;
    if (m_next_change < now)
    {
        m_next_change = now + Random.randI(m_change_min_time, m_change_max_time);
        m_height_ahead = Random.randF(m_lowest, m_highest);
    }
    def_lerp(m_height, m_height_ahead, m_change_speed, dt);
}

BodyFrame HoverDrive::frame() const
{
    BodyFrame frame = GroundDrive::frame();
    frame.velocity = m_velocity;
    frame.support = SupportKind::Air;
    return frame;
}
