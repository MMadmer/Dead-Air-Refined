#include "StdAfx.h"
#include "ai/monsters/states/monster_state_attack_melee.h"
#include "ai/monsters/state_monster.h"

void CStateMonsterAttackMelee::execute()
{
    object->set_action(ACT_ATTACK);
    if (object->control().direction().is_face_target(object->EnemyMan.known_position(), PI_DIV_3))
        object->dir().face_target(object->EnemyMan.known_position(), 800);
    else
        object->dir().face_target(object->EnemyMan.known_position(), 0, deg(15));

    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
}

bool CStateMonsterAttackMelee::check_start_conditions()
{
    return (object->MeleeChecker.can_start_melee(object->EnemyMan.get_enemy()) && object->EnemyMan.see_enemy_now());
}

bool CStateMonsterAttackMelee::check_completion()
{
    return (object->MeleeChecker.should_stop_melee(object->EnemyMan.get_enemy()));
}
