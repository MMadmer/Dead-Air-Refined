#include "StdAfx.h"
#include "ai/monsters/burer/burer_state_attack_melee.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/monster_enemy_manager.h"
#include "ai/monsters/state.h"
#include "GameObject.h"

static constexpr float burer_melee_from = 5.f; // m
static constexpr float burer_melee_until = 9.f; // m

bool CStateBurerAttackMelee::check_start_conditions()
{
    const float dist = object->Position().distance_to(object->EnemyMan.known_position());
    if (dist > burer_melee_from)
        return false;

    return true;
}

bool CStateBurerAttackMelee::check_completion()
{
    const float dist = object->Position().distance_to(object->EnemyMan.known_position());
    if (dist < burer_melee_until)
        return false;

    return true;
}
