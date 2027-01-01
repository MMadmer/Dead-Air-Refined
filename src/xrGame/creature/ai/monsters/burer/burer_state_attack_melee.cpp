#include "StdAfx.h"
#include "creature/ai/monsters/burer/burer_state_attack_melee.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/state.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
struct BurerMelee
{
    float from_within, until_beyond;
    void Read(const Tuning::Section& in)
    {
        in(from_within, "from_within");
        in(until_beyond, "until_beyond");
    }
};
const Tuning::Table<BurerMelee> g_burer_melee{"engine_burer_melee"};
} // namespace

bool CStateBurerAttackMelee::check_start_conditions()
{
    const float dist = object->Position().distance_to(object->EnemyMan.known_position());
    if (dist > g_burer_melee->from_within)
        return false;

    return true;
}

bool CStateBurerAttackMelee::check_completion()
{
    const float dist = object->Position().distance_to(object->EnemyMan.known_position());
    if (dist < g_burer_melee->until_beyond)
        return false;

    return true;
}
