#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_home_point_attack.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/ai/monsters/states/monster_ways.h"
#include "xrCore/Tuning.h"

namespace
{
struct HomeAttack
{
    u32 attempts;
    Fvector2 any_place;
    u32 any_attempts, again_after;
    float next_within, way_end;
    u32 rebuild;
    void Read(const Tuning::Section& in)
    {
        in(attempts, "attempts");
        in(any_place, "any_place", 0.f, 10000.f);
        in(any_attempts, "any_attempts");
        in(again_after, "again_after");
        in(next_within, "next_within");
        in(way_end, "way_end");
        in(rebuild, "rebuild");
    }
};
const Tuning::Table<HomeAttack> g_home_attack{"engine_monster_home_attack"};
} // namespace

// Construct Substates

// Initialize/Finalize

void CStateMonsterAttackMoveToHomePoint::select_target()
{
    const HomeAttack& rules = *g_home_attack;
    CMonsterSquad* const squad = monster_squad().get_squad(object);
    u32 const self_node = object->ai_location().level_vertex_id();

    if (m_target_node != u32(-1))
        squad->leave_cover(object);

    for (u32 i = 0; i < rules.attempts; ++i)
    {
        m_target_node = object->Home->get_place_in_cover();
        if (m_target_node != self_node)
            break;
        m_target_node = u32(-1);
    }

    if (m_target_node == u32(-1))
    {
        for (u32 i = 0; i < rules.attempts; ++i)
        {
            m_target_node = object->Home->get_place();
            if (m_target_node != self_node)
                break;
            m_target_node = u32(-1);
        }
    }

    m_selected_target_time = xr_current_time();

    if (m_target_node == u32(-1))
        object->control().path_builder().get_node_in_radius(
            self_node, rules.any_place.x, rules.any_place.y, rules.any_attempts, m_target_node);

    if (m_target_node != u32(-1))
    {
        m_target_pos = ai().level_graph().vertex_position(m_target_node);
        squad->hold_cover(object, m_target_node);
    }
}

void CStateMonsterAttackMoveToHomePoint::initialize()
{
    inherited::initialize();

    m_selected_target_time = 0;
    m_target_node = u32(-1);
    m_target_pos = object->Position();
    select_target();
}

void CStateMonsterAttackMoveToHomePoint::execute()
{
    if (m_target_node == u32(-1))
    {
        if (xr_current_time() > m_selected_target_time + g_home_attack->again_after)
            select_target();
    }
    else
    {
        float const dist_to_target = object->Position().distance_to_xz(m_target_pos);
        if (dist_to_target < g_home_attack->next_within)
            select_target();
    }

    if (m_target_node == u32(-1))
    {
        object->set_action(ACT_STAND_IDLE);
        object->path().set_target_point(
            object->EnemyMan.known_position(), object->EnemyMan.known_vertex());
    }
    else
    {
        object->set_action(ACT_RUN);
        object->path().set_target_point(m_target_pos, m_target_node);
    }

    object->path().set_rebuild_time(g_home_attack->rebuild);
    object->path().set_distance_to_end(g_home_attack->way_end);
    object->path().set_use_covers();
    const WayCovers& covers = *g_way_covers;
    object->path().set_cover_params(
        covers.cover_away.x, covers.cover_away.y, covers.cover_deviation, covers.cover_radius);
    object->path().set_use_dest_orient(false);

    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);

    object->set_state_sound(MonsterSound::eMonsterSoundAggressive, object->db().m_dwAttackSndDelay == u32(-1));
}

void CStateMonsterAttackMoveToHomePoint::finalize()
{
    inherited::finalize();
    clean();
}

void CStateMonsterAttackMoveToHomePoint::clean()
{
    inherited::finalize();

    if (m_target_node != u32(-1))
    {
        CMonsterSquad* squad = monster_squad().get_squad(object);
        squad->leave_cover(object);
    }
}

void CStateMonsterAttackMoveToHomePoint::critical_finalize()
{
    inherited::critical_finalize();
    clean();
}

// Check Start Conditions / Completion

bool CStateMonsterAttackMoveToHomePoint::check_start_conditions()
{
    if (!object->at_home())
        return true;

    if (object->kind().traits.stands_ground)
        return false;

    if (!object->enemy_accessible())
        return true;

    return false;
}

bool CStateMonsterAttackMoveToHomePoint::check_completion()
{
    if (!object->at_home())
        return false;

    if (!object->kind().traits.stands_ground)
    {
        if (!object->enemy_accessible())
            return false;
    }

    return true;
}
