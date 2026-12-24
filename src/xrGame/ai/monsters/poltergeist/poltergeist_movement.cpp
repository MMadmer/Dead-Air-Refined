#include "StdAfx.h"
#include "poltergeist_movement.h"
#include "poltergeist.h"
#include "detail_path_manager.h"

void CPoltergeisMovementManager::move_along_path(
    CPHMovementControl* movement_control, Fvector& dest_position, float time_delta)
{
    if (!m_monster->is_hidden())
    {
        inherited::move_along_path(movement_control, dest_position, time_delta);
        return;
    }

    dest_position = m_monster->m_current_position;

    // Если нет движения по пути
    if (!enabled() || path_completed() || detail().path().empty() ||
        detail().completed(m_monster->m_current_position, true) ||
        (detail().curr_travel_point_index() >= detail().path().size() - 1) || fis_zero(old_desirable_speed()))
    {
        m_speed = 0.f;
        dest_position = CalculateRealPosition();
        return;
    }

    if (time_delta < EPS)
    {
        dest_position = CalculateRealPosition();
        return;
    }

    const float desirable_speed = old_desirable_speed();
    const float desirable_dist = desirable_speed * time_delta;

    const u32 previous_travel_point = detail().curr_travel_point_index();
    const Nav::Step step = Nav::advance(detail().path(), dest_position, detail().m_current_travel_point, desirable_dist);
    if (previous_travel_point != detail().curr_travel_point_index())
        on_travel_point_change(previous_travel_point);

    if (step.length < EPS_L)
    {
        detail().m_current_travel_point = detail().path().size() - 1;
        m_speed = 0.f;
        dest_position = CalculateRealPosition();
        return;
    }

    const Fvector motion = step.motion();
    dest_position.add(step.position, motion);

    const float real_dist = motion.magnitude() + desirable_dist - step.rest;
    m_speed = 0.5f * desirable_speed + 0.5f * (real_dist / time_delta);

    // Обновить позицию
    m_monster->m_current_position = dest_position;
    m_monster->Position() = CalculateRealPosition();
    dest_position = m_monster->Position();
}

Fvector CPoltergeisMovementManager::CalculateRealPosition()
{
    Fvector ret_val = m_monster->m_current_position;
    ret_val.y += m_monster->m_height;
    return (ret_val);
}
