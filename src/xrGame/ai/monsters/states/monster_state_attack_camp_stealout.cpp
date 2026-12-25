#include "StdAfx.h"
#include "ai/monsters/states/monster_state_attack_camp_stealout.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/ai_monster_utils.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_manager.h"
#include "ai/monsters/control_path_builder.h"
#include "ai/monsters/control_path_builder_base.h"
#include "ai/monsters/monster_enemy_manager.h"
#include "ai/monsters/monster_hit_memory.h"
#include "ai/monsters/monster_sound_defs.h"
#include "ai_space.h"
#include "GameObject.h"
#include "xrEngine/Feel_Touch.h"

void CStateMonsterAttackCampStealOut::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();
}

void CStateMonsterAttackCampStealOut::execute()
{
    if (object->EnemyMan.get_my_vertex_enemy_last_seen() == u32(-1))
        return;

    object->path().set_target_point(object->EnemyMan.get_my_vertex_enemy_last_seen());
    object->path().set_rebuild_time(0);
    object->path().set_distance_to_end(0.f);
    object->path().set_use_covers(false);

    object->set_action(ACT_STEAL);
    object->anim().accel_deactivate();
    object->anim().accel_set_braking(false);
    object->set_state_sound(MonsterSound::eMonsterSoundSteal);
}

static constexpr TTime steal_out_time = 8000; // ms

bool CStateMonsterAttackCampStealOut::check_completion()
{
    if (object->EnemyMan.get_my_vertex_enemy_last_seen() == u32(-1))
        return true;
    if (object->EnemyMan.see_enemy_now())
        return true;
    if (object->HitMemory.get_last_hit_time() > time_state_started)
        return true;
    if (time_state_started + steal_out_time < time())
        return true;

    Fvector pos = ai().level_graph().vertex_position(object->EnemyMan.get_my_vertex_enemy_last_seen());
    if ((object->Position().distance_to(pos) < 2.f) && object->control().path_builder().is_path_end(0.f))
        return true;

    return false;
}

bool CStateMonsterAttackCampStealOut::check_start_conditions()
{
    if (object->EnemyMan.get_my_vertex_enemy_last_seen() == u32(-1))
        return false;
    if (object->EnemyMan.see_enemy_now())
        return false;
    return true;
}
