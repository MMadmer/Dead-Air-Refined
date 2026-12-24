////////////////////////////////////////////////////////////////////////////
//	Module 		: movement_manager_physic.cpp
//	Created 	: 03.12.2003
//  Modified 	: 03.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Movement manager : physic character movement
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "movement_manager.h"
#include "PHMovementControl.h"
#include "detail_path_manager.h"
#include "CustomMonster.h"
#include "ground_mover.h"
#include "level_path_manager.h"

#include "xrPhysics/IPHWorld.h"
#include "xrEngine/profiler.h"

float CMovementManager::speed(CPHMovementControl* movement_control) const
{
    VERIFY(movement_control);
    if (fis_zero(m_speed))
        return (0.f);

    if (movement_control->IsCharacterEnabled())
        return (movement_control->GetXZActVelInGoingDir());

    return (m_speed);
}

bool CMovementManager::move_along_path() const
{
    if (m_crossing)
        return (false);

    if (!enabled())
        return (false);

    if (!actual())
        return (false);

    if (detail().path().empty())
        return (false);

    if (detail().completed(object().Position(), true))
        return (false);

    if (detail().curr_travel_point_index() >= detail().path().size() - 1)
        return (false);

    if (fis_zero(old_desirable_speed()))
        return (false);

    return (true);
}

// The line has ended and the way goes on: a link leads there.
void CMovementManager::begin_crossing()
{
    const CLevelGraph& graph = ai().level_graph();
    const xr_vector<u32>& way = level_path().path();
    const u32 foot = level_path().intermediate_index();
    const LevelGraph::SLink* link = graph.links().between(way[foot], way[foot + 1], m_profile.links);
    if (!link || detail().path().empty())
    {
        // The ground was dug away or the line taken from it: another way.
        level_path().make_inactual();
        m_path_state = ePathStateBuildLevelPath;
        return;
    }

    const Fvector& end = graph.vertex_position(way[foot + 1]);
    m_crossing.emplace(link->kind, object().Position(), end, old_desirable_speed(), physics_world()->Gravity());
    m_crossing_time = 0.f;
    detail().lead_to(end, way[foot + 1]);
}

Fvector CMovementManager::cross(CGroundMover& mover, const float time_delta)
{
    const Fvector& from = object().Position();
    if (from.distance_to_sqr(m_crossing->at(m_crossing_time)) > 1.f)
    {
        // Somebody has put it elsewhere.
        m_crossing.reset();
        m_path_actuality = false;
        return from;
    }
    if (m_crossing->may_wait() && fis_zero(old_desirable_speed()))
    {
        m_speed = 0.f;
        return from;
    }

    m_crossing_time += time_delta;
    const Fvector place = m_crossing->at(m_crossing_time);
    const Fvector velocity = Fvector().sub(place, from).div(time_delta);
    m_speed = velocity.magnitude();
    if (m_crossing_time >= m_crossing->duration())
    {
        m_crossing.reset();
        m_path_state = ePathStateBuildDetailPath;
    }
    return mover.carry(place, velocity);
}

void CMovementManager::move_along_path(CPHMovementControl* movement_control, Fvector& dest_position, float time_delta)
{
    START_PROFILE("Build Path/Move Along Path")

    VERIFY(movement_control);

    dest_position = object().Position();
    CGroundMover mover(object(), *movement_control, detail().path(), detail().m_current_travel_point, m_nearest_objects);

    if (m_crossing)
    {
        if (movement_control->CharacterExist() && time_delta >= EPS)
            dest_position = cross(mover, time_delta);
        return;
    }

    if (!move_along_path())
    {
        m_speed = 0.f;
        dest_position = mover.stand();
        return;
    }

    if (!movement_control->CharacterExist())
        return;

    if (time_delta < EPS)
        return;

    const float desirable_speed = old_desirable_speed();
    const float desirable_dist = desirable_speed * time_delta;

    const u32 previous_travel_point = detail().m_current_travel_point;
    u32 travel_point = previous_travel_point;
    const Nav::Step step = Nav::advance(detail().path(), object().Position(), travel_point, desirable_dist);
    if (previous_travel_point != travel_point)
        on_travel_point_change(previous_travel_point);
    detail().m_current_travel_point = travel_point;

    if (step.length < EPS_L)
    {
        dest_position = step.position;
        if (travel_point + 1 < detail().path().size())
            ++detail().m_current_travel_point;
        m_speed = 0.f;
        return;
    }

    dest_position = mover.move(step, Nav::target_of(step, detail().path(), travel_point, desirable_speed), time_delta);

    const float real_dist = step.motion().magnitude() + desirable_dist - step.rest;
    m_speed = 0.5f * desirable_speed + 0.5f * (real_dist / time_delta);

    if (detail().completed(dest_position, true) && !movement_control->PhysicsOnlyMode())
    {
        movement_control->SetVelocity({0.f, 0.f, 0.f});
        m_speed = 0.f;
    }
    STOP_PROFILE
}
