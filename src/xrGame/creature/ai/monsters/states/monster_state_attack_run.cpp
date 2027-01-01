#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_attack_run.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/ai/monsters/states/monster_ways.h"

void CStateMonsterAttackRun::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();
}

void CStateMonsterAttackRun::execute()
{
    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);

    u32 const level_vertex = object->EnemyMan.known_vertex();
    Fvector const level_pos = ai().level_graph().vertex_position(level_vertex);
    object->path().set_target_point(level_pos, level_vertex);

    if (level_vertex == object->ai_location().level_vertex_id())
        object->set_action(ACT_STAND_IDLE);
    else
        object->set_action(ACT_RUN);

    object->path().set_rebuild_time(object->get_attack_rebuild_time());
    object->path().set_use_covers();
    const WayCovers& covers = *g_way_covers;
    object->path().set_cover_params(
        g_monster_ways->close_cover_from, covers.cover_away.y, covers.cover_deviation, covers.cover_radius);
    object->path().set_try_min_time(false);
    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
    object->path().extrapolate_path(true);

    object->path().set_use_dest_orient(false);

    CMonsterSquad* squad = monster_squad().get_squad(object);
    if (squad && squad->SquadActive())
    {
        const SSquadCommand& command = squad->GetCommand(object);

        if (command.is(SC_ATTACK))
        {
            object->path().set_use_dest_orient(true);
            object->path().set_dest_direction(command.direction);
        }
    }
}

void CStateMonsterAttackRun::finalize()
{
    inherited::finalize();
    object->path().extrapolate_path(false);
}

void CStateMonsterAttackRun::critical_finalize()
{
    inherited::critical_finalize();
    object->path().extrapolate_path(false);
}

bool CStateMonsterAttackRun::check_completion()
{
    const float m_fDistMin = object->MeleeChecker.get_min_distance();
    const float dist = object->MeleeChecker.distance_to_enemy(object->EnemyMan.get_enemy());

    if (dist < m_fDistMin)
        return true;

    return false;
}

bool CStateMonsterAttackRun::check_start_conditions()
{
    const float m_fDistMax = object->MeleeChecker.get_max_distance();
    const float dist = object->MeleeChecker.distance_to_enemy(object->EnemyMan.get_enemy());

    if (dist > m_fDistMax)
        return true;

    return false;
}
