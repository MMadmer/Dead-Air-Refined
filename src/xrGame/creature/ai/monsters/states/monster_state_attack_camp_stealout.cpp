#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_attack_camp_stealout.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_ambush.h"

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

bool CStateMonsterAttackCampStealOut::check_completion()
{
    if (object->EnemyMan.get_my_vertex_enemy_last_seen() == u32(-1))
        return true;
    if (object->EnemyMan.see_enemy_now())
        return true;
    if (object->HitMemory.get_last_hit_time() > time_state_started)
        return true;
    if (time_state_started + g_monster_ambush->steals_out < time())
        return true;

    Fvector pos = ai().level_graph().vertex_position(object->EnemyMan.get_my_vertex_enemy_last_seen());
    if ((object->Position().distance_to(pos) < g_monster_ambush->there_within) &&
        object->control().path_builder().is_path_end(0.f))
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
