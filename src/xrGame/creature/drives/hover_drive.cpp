// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/drives/hover_drive.h"
#include "creature/CustomMonster.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/detail_path_manager.h"
#include "creature/movement_manager.h"
#include "xrNav/Path.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "object/GameObject.h"
#include "creature/drives/drives_data.h"

namespace
{
// configs\engine\creature_drives.ltx
struct HoverData
{
    float height_at_first;
    float height_change;
    Ivector2 changes_every; // ms
    float lowest;
    float highest;

    void Read(const Tuning::Section& in)
    {
        in(height_at_first, "height_at_first");
        in(height_change, "height_change");
        in(changes_every, "changes_every", 0, type_max<s32>);
        in(lowest, "lowest");
        in(highest, "highest");
    }
};
const Tuning::Table<HoverData> g_hover{"engine_drives_hover"};
} // namespace

void HoverDrive::load(pcstr section)
{
    m_change_speed = pSettings->read_if_exists<float>(section, "Height_Change_Velocity", g_hover->height_change);
    m_change_min_time = pSettings->read_if_exists<u32>(section, "Height_Change_Min_Time", g_hover->changes_every.x);
    m_change_max_time = pSettings->read_if_exists<u32>(section, "Height_Change_Max_Time", g_hover->changes_every.y);
    m_lowest = pSettings->read_if_exists<float>(section, "Height_Min", g_hover->lowest);
    m_highest = pSettings->read_if_exists<float>(section, "Height_Max", g_hover->highest);
}

void HoverDrive::reinit()
{
    rise_from_here();
    m_height_ahead = g_hover->height_at_first;
    sink();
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
    m_height = g_hover->height_at_first;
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
        line.passed_point() = u32(line.path().size() - 1);
        way.set_speed(0.f);
        return;
    }

    const Fvector motion = step.motion();
    m_ground.add(step.position, motion);
    const float real_dist = motion.magnitude() + desirable_dist - step.rest;
    way.set_speed(g_drives->shown(desirable_speed, real_dist / dt));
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
