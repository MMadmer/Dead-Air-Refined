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

void CMovementManager::move_along_path(CPHMovementControl* movement_control, Fvector& dest_position, float time_delta)
{
    START_PROFILE("Build Path/Move Along Path")

    VERIFY(movement_control);

    dest_position = object().Position();
    CGroundMover mover(object(), *movement_control, detail().path(), detail().m_current_travel_point, m_nearest_objects);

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
