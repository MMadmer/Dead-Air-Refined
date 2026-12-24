#include "StdAfx.h"
#include "ai/monsters/zombie/zombie_state_attack_run.h"
#include "ai/monsters/state_monster.h"
#include "sound_player.h"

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
    object->path().set_rebuild_time(100 + u32(50.f * dist));
    object->path().set_distance_to_end(2.5f);
    object->path().set_use_covers(false);

    CMonsterSquad* squad = monster_squad().get_squad(object);
    bool squad_active = squad && squad->SquadActive();

    SSquadCommand command;
    squad->GetCommand(object, command);
    if (!squad_active || (command.type != SC_ATTACK))
        squad_active = false;

    if (squad_active)
    {
        object->path().set_use_dest_orient(true);
        object->path().set_dest_direction(command.direction);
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

static constexpr TTime zombie_run_time = 10000; // ms

void CStateZombieAttackRun::choose_action()
{
    // for test
    action = object->HitMemory.is_hit() ? ACT_RUN : ACT_WALK_FWD;

    //// check if its a strong monster

}
