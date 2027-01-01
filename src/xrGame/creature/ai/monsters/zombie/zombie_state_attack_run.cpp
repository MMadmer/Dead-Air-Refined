#include "StdAfx.h"
#include "creature/ai/monsters/zombie/zombie_state_attack_run.h"
#include "creature/sound_player.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
struct ZombieAttack
{
    float way_end;
    u32 rebuild;
    float rebuild_metre;
    void Read(const Tuning::Section& in)
    {
        in(way_end, "way_end");
        in(rebuild, "rebuild");
        in(rebuild_metre, "rebuild_metre");
    }
};
const Tuning::Table<ZombieAttack> g_zombie_attack{"engine_zombie_attack"};
} // namespace

void CStateZombieAttackRun::initialize()
{
    inherited::initialize();
    m_time_action_change = 0;
    action = ACT_WALK_FWD;

    object->path().prepare_builder();
}

void CStateZombieAttackRun::execute()
{
    const float dist = object->EnemyMan.known_position().distance_to(object->Position());

    object->path().set_try_min_time(false);

    object->path().set_target_point(object->EnemyMan.get_enemy_position(), object->EnemyMan.get_enemy_vertex());
    object->path().set_rebuild_time(g_zombie_attack->rebuild + u32(g_zombie_attack->rebuild_metre * dist));
    object->path().set_distance_to_end(g_zombie_attack->way_end);
    object->path().set_use_covers(false);

    CMonsterSquad* squad = monster_squad().get_squad(object);
    if (squad && squad->SquadActive() && squad->GetCommand(object).is(SC_ATTACK))
    {
        object->path().set_use_dest_orient(true);
        object->path().set_dest_direction(squad->GetCommand(object).direction);
    }
    else
        object->path().set_use_dest_orient(false);

    choose_action();
    object->anim().m_tAction = action;

    if (action == ACT_RUN)
        object->path().set_try_min_time(true);

    object->sound().play(MonsterSound::eMonsterSoundAggressive, 0, 0, object->db().m_dwAttackSndDelay);
    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);
}

bool CStateZombieAttackRun::check_completion()
{
    const float m_fDistMin = object->MeleeChecker.get_min_distance();
    const float dist = object->MeleeChecker.distance_to_enemy(object->EnemyMan.get_enemy());

    if (dist < m_fDistMin)
        return true;

    return false;
}

bool CStateZombieAttackRun::check_start_conditions()
{
    const float m_fDistMax = object->MeleeChecker.get_max_distance();
    const float dist = object->MeleeChecker.distance_to_enemy(object->EnemyMan.get_enemy());

    if (dist > m_fDistMax)
        return true;

    return false;
}

void CStateZombieAttackRun::choose_action()
{
    // for test
    action = object->HitMemory.is_hit() ? ACT_RUN : ACT_WALK_FWD;

    //// check if its a strong monster

}
