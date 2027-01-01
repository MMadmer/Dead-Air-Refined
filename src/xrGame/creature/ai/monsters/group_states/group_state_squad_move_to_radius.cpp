#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_squad_move_to_radius.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/state.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_ways.h"
#include "xrCore/Tuning.h"

namespace
{
struct PackRing
{
    float spread, begins, astray, there_within, straight_within;
    void Read(const Tuning::Section& in)
    {
        in(spread, "spread");
        in(begins, "begins");
        in(astray, "astray");
        in(there_within, "there_within");
        in(straight_within, "straight_within");
    }
};
const Tuning::Table<PackRing> g_pack_ring{"engine_pack_attack_ring"};
} // namespace

// CStateGroupSquadMoveToRadiusEx with path rebuild options

void CStateGroupSquadMoveToRadiusEx::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();
}

void CStateGroupSquadMoveToRadiusEx::execute()
{
    CMonsterSquad* squad = monster_squad().get_squad(object);
    if (squad && squad->SquadActive())
    {
        if (squad->number_of(object))
        {
            const PackRing& ring = *g_pack_ring;
            const float m_Angle = deg2rad(ring.spread) / (squad->alive_count() - 1) * (squad->number_of(object) - 1);
            const float m_Delta_Angle = Random.randF(deg2rad(ring.astray) / (squad->alive_count() - 1));
            float m_heading, m_pitch;
            const Fvector m_enemy_position = object->EnemyMan.known_position();

            Fvector to_direction = object->Home->get_home_point();
            to_direction.sub(m_enemy_position);
            to_direction.normalize_safe();

            to_direction.getHP(m_heading, m_pitch);
            m_heading = angle_normalize(m_heading - deg2rad(ring.begins) + m_Angle + m_Delta_Angle);
            to_direction.setHP(m_heading, m_pitch);
            data.point.x = m_enemy_position.x + data.completion_dist * to_direction.x;
            data.point.y = m_enemy_position.y + data.completion_dist * to_direction.y;
            data.point.z = m_enemy_position.z + data.completion_dist * to_direction.z;
            if (!ai().level_graph().valid_vertex_position(data.point))
            {
                data.point = object->EnemyMan.known_position();
            }
        }
        else
        {
            data.point = object->EnemyMan.known_position();
        }
    }
    else
    {
        data.point = object->EnemyMan.known_position();
    }
    object->set_action(data.action.action);
    object->anim().SetSpecParams(data.action.spec_params);

    object->path().set_target_point(data.point, data.vertex);
    object->path().set_rebuild_time(data.time_to_rebuild);
    object->path().set_distance_to_end(g_pack_ring->there_within);
    object->path().set_use_covers();
    const WayCovers& covers = *g_way_covers;
    object->path().set_cover_params(
        covers.cover_away.x, covers.cover_away.y, covers.cover_deviation, covers.cover_radius);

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

bool CStateGroupSquadMoveToRadiusEx::check_completion()
{
    if (data.action.time_out != 0)
    {
        if (time_state_started + data.action.time_out < Device.dwTimeGlobal)
            return true;
    }
    const float there_within = g_pack_ring->there_within;
    if (object->Position().distance_to_xz(object->EnemyMan.known_position()) < data.completion_dist - there_within)
        return true;
    if (data.point.distance_to_xz(object->Position()) <= there_within)
        return true;
    return false;
}

// CStateGroupSquadMoveToRadiusEx with path rebuild options

void CStateGroupSquadMoveToRadius::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();
}

void CStateGroupSquadMoveToRadius::execute()
{
    const Fvector m_enemy_position = object->EnemyMan.known_position();

    Fvector to_direction = object->Position();
    to_direction.sub(m_enemy_position);
    to_direction.normalize_safe();

    data.point.x = m_enemy_position.x + data.completion_dist * to_direction.x;
    data.point.y = m_enemy_position.y + data.completion_dist * to_direction.y;
    data.point.z = m_enemy_position.z + data.completion_dist * to_direction.z;
    if (!ai().level_graph().valid_vertex_position(data.point))
    {
        data.point = object->EnemyMan.known_position();
    }

    object->set_action(data.action.action);
    object->anim().SetSpecParams(data.action.spec_params);

    object->path().set_target_point(data.point, data.vertex);
    object->path().set_rebuild_time(data.time_to_rebuild);
    object->path().set_distance_to_end(g_pack_ring->straight_within);
    object->path().set_use_covers();
    const WayCovers& covers = *g_way_covers;
    object->path().set_cover_params(
        covers.cover_away.x, covers.cover_away.y, covers.cover_deviation, covers.cover_radius);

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

bool CStateGroupSquadMoveToRadius::check_completion()
{
    if (data.action.time_out != 0)
    {
        if (time_state_started + data.action.time_out < Device.dwTimeGlobal)
            return true;
    }

    if (data.point.distance_to_xz(object->Position()) <= g_pack_ring->straight_within)
        return true;

    return false;
}
