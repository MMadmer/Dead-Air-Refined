#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_hitted_hide.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
struct FearOfHit
{
    float safe_beyond, runs_for;
    void Read(const Tuning::Section& in)
    {
        in(safe_beyond, "safe_beyond");
        in(runs_for, "runs_for");
    }
};
const Tuning::Table<FearOfHit> g_fear_of_hit{"engine_monster_fear_hit"};
} // namespace

void CStateMonsterHittedHide::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();
}

void CStateMonsterHittedHide::execute()
{
    object->set_action(ACT_RUN);
    object->set_state_sound(MonsterSound::eMonsterSoundPanic);
    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);
    object->path().set_retreat_from_point(object->HitMemory.get_last_hit_position());
    object->path().set_generic_parameters();
}

bool CStateMonsterHittedHide::check_start_conditions()
{
    if (object->HitMemory.is_hit() && !object->EnemyMan.get_enemy())
        return true;
    return false;
}

bool CStateMonsterHittedHide::check_completion()
{
    const float dist = object->Position().distance_to(object->HitMemory.get_last_hit_position());

    // good dist
    if (dist < g_fear_of_hit->safe_beyond)
        return false;
    if (time_state_started + g_fear_of_hit->runs_for > Device.dwTimeGlobal)
        return false;

    return true;
}
