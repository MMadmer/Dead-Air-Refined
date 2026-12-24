////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_movement_manager_obstacles.cpp
//	Created 	: 27.03.2007
//  Modified 	: 27.03.2007
//	Author		: Dmitriy Iassenev
//	Description : Stalker movement manager: dynamic obstacles avoidance
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "stalker_movement_manager_obstacles.h"
#include "stalker_movement_manager_space.h"
#include "ai_space.h"
#include "ai/stalker/ai_stalker.h"
#include "restricted_object_obstacle.h"
#include "level_path_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "detail_path_manager.h"
#include "stalker_animation_manager.h"
#include "level_path_builder.h"

#include "ai_debug.h"

static const u32 fail_check_time = 1000;

stalker_movement_manager_obstacles::stalker_movement_manager_obstacles(CAI_Stalker* object)
    : inherited(object), m_last_dest_vertex_id(u32(-1)), m_last_fail_time(0), m_failed_to_build_path(false)
{
    open_doors();
    m_static_obstacles.construct(this, m_failed_to_build_path);
    m_dynamic_obstacles.construct(this, m_failed_to_build_path);
}

void stalker_movement_manager_obstacles::Load(LPCSTR section)
{
    inherited::Load(section);

    level_path_builder().use_delay_after_fail(false);
}

CRestrictedObject* stalker_movement_manager_obstacles::create_restricted_object()
{
    m_restricted_object =
        xr_new<CRestrictedObjectObstacle>(&object(), m_static_obstacles.active_query(), m_dynamic_obstacles.active_query());

    return (m_restricted_object);
}

void stalker_movement_manager_obstacles::rebuild_path()
{
    level_path().make_inactual();

    // building level path
    set_build_path_at_once();
    update_path();

    // building detail path
    set_build_path_at_once();
    update_path();
}

bool stalker_movement_manager_obstacles::apply_border(const obstacles_query& query)
{
    u32 start_vertex_id = object().ai_location().level_vertex_id();
    u32 dest_vertex_id = level_path().dest_vertex_id();
    CLevelGraph& graph = ai().level_graph();

    restricted_object().CRestrictedObject::add_border(start_vertex_id, dest_vertex_id);

    AREA::const_iterator B = query.area().begin(), I = B;
    AREA::const_iterator E = query.area().end();
    for (; I != E; ++I)
    {
        if ((*I == dest_vertex_id))
            continue;

        if (*I == start_vertex_id)
            continue;

        graph.set_mask_no_check(*I);
    }

    return (true);
}

void stalker_movement_manager_obstacles::remove_border(const obstacles_query& query)
{
    restricted_object().CRestrictedObject::remove_border();
    CLevelGraph& graph = ai().level_graph();
    AREA::const_iterator I = query.area().begin();
    AREA::const_iterator E = query.area().end();
    for (; I != E; ++I)
        graph.clear_mask_no_check(*I);
}

bool stalker_movement_manager_obstacles::can_build_restricted_path(const obstacles_query& query)
{
    if (!apply_border(query))
    {
        VERIFY(!restricted_object().applied());
        return (false);
    }

    using evaluator_type = SBaseParameters<float, u32, u32>;

    m_failed_to_build_path = !ai().graph_engine().search(ai().level_graph(), object().ai_location().level_vertex_id(),
        level_path().dest_vertex_id(), &m_temp_path, evaluator_type(type_max<_dist_type>, _iteration_type(-1), 4096));

    remove_border(query);

    VERIFY(!restricted_object().applied());

    return (!m_failed_to_build_path);
}

void stalker_movement_manager_obstacles::move_along_path_impl(
    CPHMovementControl* movement_control, Fvector& dest_position, float time_delta)
{
    if (psAI_Flags.test(aiObstaclesAvoidingStatic))
    {
        m_dynamic_obstacles.update();
        if (!m_dynamic_obstacles.movement_enabled())
        {
            stand_on_path(movement_control, dest_position, time_delta);
            return;
        }
    }

    m_static_obstacles.update();

    if (
        (!psAI_Flags.test(aiObstaclesAvoidingStatic) && m_dynamic_obstacles.need_path_to_rebuild()) ||
        m_static_obstacles.need_path_to_rebuild())
        rebuild_path();

    walk_along_path(movement_control, dest_position, time_delta);
}

void stalker_movement_manager_obstacles::move_along_path(
    CPHMovementControl* movement_control, Fvector& dest_position, float time_delta)
{
    if (has_to_stand(time_delta))
    {
        stand_on_path(movement_control, dest_position, time_delta);
        return;
    }

    if (!psAI_Flags.test(aiObstaclesAvoiding))
    {
        walk_along_path(movement_control, dest_position, time_delta);
        return;
    }

    if (Device.dwTimeGlobal < (m_last_fail_time + fail_check_time))
    {
        walk_along_path(movement_control, dest_position, time_delta);
        return;
    }

    if (!move_along_path())
    {
        walk_along_path(movement_control, dest_position, time_delta);
        return;
    }

    move_along_path_impl(movement_control, dest_position, time_delta);
}

const float& stalker_movement_manager_obstacles::prediction_speed() const
{
    return (object().animation().target_speed());
}

void stalker_movement_manager_obstacles::remove_links(IGameObject* object)
{
    inherited::remove_links(object);
    m_static_obstacles.remove_links(object);
    m_dynamic_obstacles.remove_links(object);
}
