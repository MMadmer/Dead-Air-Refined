#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_attack.h"
#include "creature/ai/monsters/brain_rows.h"
#include "creature/ai/monsters/states/monster_state_attack_camp.h"
#include "creature/ai/monsters/states/monster_state_attack_melee.h"
#include "creature/ai/monsters/states/monster_state_attack_on_run.h"
#include "creature/ai/monsters/states/monster_state_attack_run.h"
#include "creature/ai/monsters/states/monster_state_attack_run_attack.h"
#include "creature/ai/monsters/states/monster_state_find_enemy.h"
#include "creature/ai/monsters/states/monster_state_home_point_attack.h"
#include "creature/ai/monsters/states/monster_state_steal.h"
#include "creature/ai/monsters/states/state_hide_from_point.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "object/entity_alive.h"
#include "xrEngine/ObjectRef.h"
#include "creature/ai/monsters/states/monster_attack.h"

std::span<const StateNode> CStateMonsterAttack::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterAttackRun>(eStateAttack_Run),
        state_node<CStateMonsterAttackMelee>(eStateAttack_Melee),
        state_node<CStateMonsterAttackRunAttack>(eStateAttack_RunAttack),
        state_node<CStateMonsterAttackOnRun>(eStateAttack_Attack_On_Run),
        state_node<CStateMonsterHideFromPoint>(eStateAttack_RunAway),
        state_node<CStateMonsterFindEnemy>(eStateAttack_FindEnemy),
        state_node<CStateMonsterSteal>(eStateAttack_Steal),
        state_node<CStateMonsterAttackCamp>(eStateAttackCamp),
        state_node<CStateMonsterAttackMoveToHomePoint>(eStateAttack_MoveToHomePoint),
    };
    return nodes;
}

std::span<const Skills::Row> CStateMonsterAttack::rows() const { return BrainRows::attack; }

void CStateMonsterAttack::initialize()
{
    inherited::initialize();
    object->MeleeChecker.init_attack();
}

void CStateMonsterAttack::execute()
{
    inherited::execute();

    if (CMonsterSquad* squad = monster_squad().get_squad(object))
    {
        SMemberGoal goal;
        goal.type = MG_AttackEnemy;
        goal.entity = const_cast<CEntityAlive*>(object->EnemyMan.get_enemy());
        squad->UpdateGoal(object, goal);
    }
}

void CStateMonsterAttack::setup_substates()
{
    if (current_substate != eStateAttack_RunAway)
        return;

    SStateHideFromPoint data;
    data.point = object->EnemyMan.get_enemy_position();
    data.accelerated = true;
    data.braking = false;
    data.accel_type = eAT_Aggressive;
    data.distance = g_monster_attack->retreats;
    data.action.action = ACT_RUN;
    data.action.sound_type = MonsterSound::eMonsterSoundAggressive;
    data.action.sound_delay = object->db().m_dwAttackSndDelay;
    data.action.time_out = g_monster_attack->retreats_for;
    get_state_current()->configure(data);
}
