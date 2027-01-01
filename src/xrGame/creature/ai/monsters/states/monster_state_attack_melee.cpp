#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_attack_melee.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/states/monster_attack.h"

void CStateMonsterAttackMelee::execute()
{
    object->set_action(ACT_ATTACK);
    if (object->control().direction().is_face_target(
            object->EnemyMan.known_position(), deg2rad(g_monster_attack->faces_within)))
        object->dir().face_target(object->EnemyMan.known_position(), g_monster_attack->turns_after);
    else
        object->dir().face_target(object->EnemyMan.known_position(), 0, deg(g_monster_attack->turns_past));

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
