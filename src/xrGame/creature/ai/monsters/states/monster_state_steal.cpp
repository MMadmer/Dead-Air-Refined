#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_steal.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "xrCore/Tuning.h"

namespace
{
struct MonsterStealing
{
    Fvector2 distance;
    void Read(const Tuning::Section& in)
    {
        in(distance, "distance", 0.f, 10000.f);
    }
};
const Tuning::Table<MonsterStealing> g_monster_stealing{"engine_monster_attack_stealing"};
} // namespace

void CStateMonsterSteal::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();
}

void CStateMonsterSteal::execute()
{
    object->set_action(ACT_STEAL);
    object->anim().accel_activate(eAT_Calm);
    object->anim().accel_set_braking(false);
    object->path().set_target_point(object->EnemyMan.get_enemy_position(), object->EnemyMan.get_enemy_vertex());
    object->path().set_generic_parameters();
    object->set_state_sound(MonsterSound::eMonsterSoundSteal);
}

bool CStateMonsterSteal::check_completion() { return (!check_conditions()); }
bool CStateMonsterSteal::check_start_conditions() { return (check_conditions()); }
bool CStateMonsterSteal::check_conditions()
{
    // if i see enemy
    if (!object->EnemyMan.see_enemy_now())
        return false;

    // This is the only enemy
    if (object->EnemyMan.get_enemies_count() > 1)
        return false;

    // There is extended info about enemy?
    if (!object->EnemyMan.get_flags().is(FLAG_ENEMY_STATS_NOT_READY))
    {
        // Enemy is not moving fast
        if (object->EnemyMan.get_flags().is(FLAG_ENEMY_GO_FARTHER_FAST))
            return false;

        // Enemy doesn't know about me
        if (!object->EnemyMan.get_flags().is(FLAG_ENEMY_DOESNT_KNOW_ABOUT_ME))
            return false;
    }

    // Don't hear dangerous sounds
    if (object->hear_dangerous_sound)
        return false;

    // Don't get hitted
    if (object->HitMemory.is_hit())
        return false;

    // check distance to enemy
    const float dist = object->MeleeChecker.distance_to_enemy(object->EnemyMan.get_enemy());
    if (dist < g_monster_stealing->distance.x)
        return false;
    else if (dist > g_monster_stealing->distance.y)
        return false;

    return true;
}
