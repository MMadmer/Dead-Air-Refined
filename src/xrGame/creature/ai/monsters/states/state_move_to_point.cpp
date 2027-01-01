#include "StdAfx.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/detail_path_manager.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_ways.h"

void CStateMonsterMoveToPoint::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();
}

void CStateMonsterMoveToPoint::execute()
{
    object->set_action(data.action.action);
    object->anim().SetSpecParams(data.action.spec_params);

    object->path().set_target_point(data.point, data.vertex);
    object->path().set_generic_parameters();
    object->path().set_distance_to_end(data.completion_dist);

    if (data.accelerated)
    {
        object->anim().accel_activate(EAccelType(data.accel_type));
        object->anim().accel_set_braking(data.braking);
    }

    if (data.action.sound_type != u32(-1))
    {
        object->set_state_sound(data.action.sound_type, data.action.sound_delay == u32(-1));
    }
}

bool CStateMonsterMoveToPoint::check_completion()
{
    if (data.action.time_out != 0)
    {
        if (time_state_started + data.action.time_out < Device.dwTimeGlobal)
            return true;
    }

    const bool real_path_end = ((fis_zero(data.completion_dist)) ?
            (data.point.distance_to_xz(object->Position()) < ai().level_graph().header().cell_size()) :
            true);
    if (object->control().path_builder().is_path_end(data.completion_dist) && real_path_end)
        return true;

    return false;
}

// CStateMonsterMoveToPointEx with path rebuild options

void CStateMonsterMoveToPointEx::initialize()
{
    inherited::initialize();
    m_path_awaited_since = time_state_started;
    object->path().prepare_builder();
}

void CStateMonsterMoveToPointEx::execute()
{
    object->set_action(data.action.action);
    object->anim().SetSpecParams(data.action.spec_params);

    object->path().set_target_point(data.point, data.vertex);
    object->path().set_rebuild_time(data.time_to_rebuild);
    object->path().set_distance_to_end(data.completion_dist);
    object->path().set_use_covers();
    const WayCovers& covers = *g_way_covers;
    object->path().set_cover_params(
        covers.cover_away.x, covers.cover_away.y, covers.cover_deviation, covers.cover_radius);

    if (data.target_direction.magnitude() > 0.0001f)
    {
        object->path().set_use_dest_orient(true);
        object->path().set_dest_direction(data.target_direction);
    }
    else
    {
        object->path().set_use_dest_orient(false);
    }

    if (data.accelerated)
    {
        object->anim().accel_activate(EAccelType(data.accel_type));
        object->anim().accel_set_braking(data.braking);
    }

    if (data.action.sound_type != u32(-1))
    {
        object->set_state_sound(data.action.sound_type, data.action.sound_delay == u32(-1));
    }
}

bool CStateMonsterMoveToPointEx::check_completion()
{
    if (data.action.time_out != 0)
    {
        if (time_state_started + data.action.time_out < Device.dwTimeGlobal)
            return true;
    }

    Fvector const self_pos = object->Position();
    float const dist_to_target = data.point.distance_to_xz(self_pos);
    float const completion_dist = _max(data.completion_dist, ai().level_graph().header().cell_size());

    // Until a path of this walk is built, the end seen below is that of the former one. Whoever is far from the player
    // thinks so seldom that the path comes only at the second or the third thought, and nothing is built before whoever
    // lies has stood up.
    CControl_Manager& control = object->control();
    const bool has_path = control.path_builder().detail().time_path_built() >= time_state_started;
    if (!has_path && control.get_capturer(ControlCom::eControlPath) != &object->path())
        m_path_awaited_since = Device.dwTimeGlobal;
    if (Device.dwTimeGlobal < (has_path ? time_state_started + g_monster_ways->begun_after :
                                             m_path_awaited_since + g_monster_ways->awaited))
    {
        if (dist_to_target > completion_dist)
            return false;
    }

    bool const real_path_end =
        fis_zero(data.completion_dist) ? dist_to_target < ai().level_graph().header().cell_size() : true;

    if (object->control().path_builder().is_path_end(data.completion_dist) && real_path_end)
        return true;

    return false;
}
