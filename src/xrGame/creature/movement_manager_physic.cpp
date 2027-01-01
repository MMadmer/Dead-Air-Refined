////////////////////////////////////////////////////////////////////////////
//	Module 		: movement_manager_physic.cpp
//	Created 	: 03.12.2003
//  Modified 	: 03.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Movement manager : physic character movement
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/movement_manager.h"
#include "creature/movement_tuning.h"
#include "object/PHMovementControl.h"
#include "creature/detail_path_manager.h"
#include "creature/CustomMonster.h"
#include "level/level_path_manager.h"

#include "xrPhysics/IPHWorld.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "xrNav/Crossing.h"
#include "xrNav/Profile.h"

float CMovementManager::speed(CPHMovementControl* movement_control) const
{
    VERIFY(movement_control);
    if (fis_zero(m_speed))
        return (0.f);

    if (movement_control->IsCharacterEnabled())
        return (movement_control->GetFlatActVelInGoingDir());

    return (m_speed);
}

bool CMovementManager::goes_along_path() const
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

std::optional<CMovementManager::Crossed> CMovementManager::cross(const float time_delta)
{
    const Fvector& from = object().Position();
    if (from.distance_to_sqr(m_crossing->at(m_crossing_time)) > _sqr(g_movement_tuning->off_crossing))
    {
        // Somebody has put it elsewhere.
        m_crossing.reset();
        m_path_actuality = false;
        return {};
    }
    if (m_crossing->may_wait() && fis_zero(old_desirable_speed()))
    {
        m_speed = 0.f;
        return {};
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
    return Crossed{place, velocity};
}
