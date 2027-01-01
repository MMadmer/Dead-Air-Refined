#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_attack_run_attack.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_attack.h"

void CStateMonsterAttackRunAttack::initialize()
{
    inherited::initialize();

    object->m_time_last_attack_success = 0;
}

void CStateMonsterAttackRunAttack::execute()
{
    object->set_action(ACT_RUN);
    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
    object->anim().SetSpecParams(ASP_ATTACK_RUN);
}

bool CStateMonsterAttackRunAttack::check_start_conditions()
{
    const float dist = object->MeleeChecker.distance_to_enemy(object->EnemyMan.get_enemy());

    if (dist > object->db().m_run_attack_start_dist)
        return false;
    if (dist < object->MeleeChecker.get_min_distance())
        return false;

    // check angle
    if (!object->control().direction().is_face_target(
            object->EnemyMan.known_position(), deg(g_monster_attack->run_attack_within)))
        return false;

    // try to build path
    Fvector target_position;
    target_position.mad(object->Position(), object->Direction(), object->db().m_run_attack_path_dist);

    return true;
}

bool CStateMonsterAttackRunAttack::check_completion()
{
    if (!object->control().path_builder().is_moving_on_path() || (object->m_time_last_attack_success != 0))
        return true;
    return false;
}
