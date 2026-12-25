#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_attack.h"
#include "creature/ai/monsters/states/monster_state_attack_on_run.h"
#include "creature/ai/monsters/states/monster_state_home_point_attack.h"
#include "creature/ai/monsters/states/monster_state_attack_melee.h"
#include "creature/ai/monsters/states/monster_state_attack_run_attack.h"
#include "creature/ai/monsters/states/state_hide_from_point.h"
#include "creature/ai/monsters/states/monster_state_find_enemy.h"
#include "creature/ai/monsters/group_states/group_state_squad_move_to_radius.h"
#include "creature/ai/monsters/group_states/group_state_custom.h"
#include "creature/ai/monsters/group_states/group_state_attack_run.h"
#include "object/entity_alive.h"
#include "player/Actor.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/parts/pack_scenes.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "creature/ai/perception/beliefs.h"
#include "object/Entity.h"
#include "object/GameObject.h"

std::span<const StateNode> CStateGroupAttack::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateGroupAttackRun>(eStateAttack_Run),
        state_node<CStateMonsterAttackMelee>(eStateAttack_Melee),
        state_node<CStateMonsterAttackRunAttack>(eStateAttack_RunAttack),
        state_node<CStateMonsterAttackOnRun>(eStateAttack_Attack_On_Run),
        state_node<CStateMonsterHideFromPoint>(eStateAttack_RunAway),
        state_node<CStateMonsterFindEnemy>(eStateAttack_FindEnemy),
        state_node<CStateMonsterAttackMoveToHomePoint>(eStateAttack_MoveToHomePoint),
        state_node<CStateGroupSquadMoveToRadius>(eStateCustom),
        state_node<CStateGroupSquadMoveToRadius>(eStateAttack_AttackHidden),
        state_node<CStateGroupSquadMoveToRadius>(eStateAttackCamp),
        state_node<CStateGroupSquadMoveToRadiusEx>(eStateAttack_Steal),
        state_node<CStateCustomGroup>(eStateAttack_ControlFire),
    };
    return nodes;
}

void CStateGroupAttack::initialize()
{
    inherited::initialize();

    object->MeleeChecker.init_attack();
    m_drive_out = false;

    m_enemy = object->EnemyMan.get_enemy();

    CMonsterSquad* squad = monster_squad().get_squad(object);

    if (squad)
    {
        SMemberGoal goal;

        goal.type = MG_AttackEnemy;
        goal.entity = const_cast<CEntityAlive*>(m_enemy.get());

        if (!squad->number_of(object))
        {
            squad->SetLeader(object);
            squad->number_by_distance(object->EnemyMan.known_position());
            squad->share_enemy(object->EnemyMan.get_enemy());
        }

        squad->UpdateGoal(object, goal);
        squad->UpdateSquadCommands();
    }

    // object->EnemyMan.update(); - may cause enemy returned by EnemyMan be invalid next execute

    m_time_next_run_away = 0;
    m_time_start_check_behinder = 0;
    m_time_start_behinder = 0;
    m_delta_distance = Random.randF(0, 3);
}

void CStateGroupAttack::finalize()
{
    inherited::finalize();
    if (CEntityAlive* enemy = const_cast<CEntityAlive*>(m_enemy.get()))
        enemy->is_agresive(false);
    object->EnemyMan.script_enemy();
}

void CStateGroupAttack::critical_finalize()
{
    inherited::critical_finalize();

    if (m_enemy && !m_enemy->g_Alive())
    {
        CEntityAlive* enemy = const_cast<CEntityAlive*>(m_enemy.get());
        enemy->is_agresive(false);
        enemy->is_start_attack(false);
    }
    object->EnemyMan.script_enemy();
}

void CStateGroupAttack::execute()
{
    bool can_attack_on_move = object->can_attack_on_move();
    CEntityAlive* enemy = const_cast<CEntityAlive*>(object->EnemyMan.get_enemy());

    bool const enemy_is_actor = !!smart_cast<CActor*>(enemy);

    const Fvector3 enemy_pos = object->EnemyMan.known_position();

    const bool enemy_at_max_home = object->Home->at_home(enemy_pos);
    const bool enemy_at_mid_home = object->Home->at_mid_home(enemy_pos);

    if (enemy == object->EnemyMan.get_script_enemy())
    {
        object->EnemyMemory.learn(*enemy, Perception::Source::script);
        object->EnemyMan.script_enemy();

        if (!object->EnemyMan.get_enemy())
        {
            object->SetEnemy(enemy);
        }
    }

    bool aggressive = false;

    if (object->Home->is_aggressive())
    {
        aggressive = true;
    }
    else
    {
        if (!enemy_is_actor)
        {
            aggressive = true;
        }

        if (enemy_at_mid_home)
        {
            if (object->hear_dangerous_sound)
            {
                aggressive = true;
            }
        }

        if (enemy_at_max_home)
        {
            if (object->Position().distance_to(enemy_pos) <= 6.f)
            {
                aggressive = true;
            }
        }
        else
        {
            aggressive = false;
        }
    }

    CMonsterSquad* squad = monster_squad().get_squad(object);

    // now, if found reasons to be aggressive, mark home to be in danger
    if (aggressive)
    {
        if (squad)
        {
            squad->set_home_in_danger();
        }
    }

    // if home is still aggressive, we're aggressive until it lasts
    if (squad && squad->home_in_danger())
    {
        aggressive = true;
    }

    if (check_home_point())
    {
        if (prev_substate == eStateAttack_MoveToHomePoint)
        {
            if (get_state_current()->check_completion())
            {
                select_state(eStateAttack_FindEnemy);
            }
        }
        else
        {
            select_state(eStateAttack_MoveToHomePoint);
        }
    }
    else
    {
        bool b_melee = false;

        if (prev_substate == eStateAttack_Melee)
        {
            if (!get_state_current()->check_completion())
            {
                b_melee = true;
            }
        }
        else if (get_state(eStateAttack_Melee)->check_start_conditions())
        {
            b_melee = true;
        }

        if (!can_attack_on_move && b_melee)
        {
            // check if enemy is behind me for a long time
            // [TODO] make specific state and replace run_away state (to avoid rotation jumps)
            if (check_behinder())
            {
                select_state(eStateAttack_RunAway);
            }
            else
            {
                select_state(eStateAttack_Melee);
            }
        }
        else
        {
            if (aggressive)
            {
                if (scenes.playing())
                {
                    scenes.stop();
                }

                select_state(can_attack_on_move ? eStateAttack_Attack_On_Run : eStateAttack_Run);
            }
            else
            {
                switch (prev_substate)
                {
                case eStateAttack_Steal:
                    if (get_state_current()->check_completion())
                    {
                        select_state(eStateAttack_AttackHidden);
                    }
                    break;

                case eStateAttack_AttackHidden:
                    if (get_state_current()->check_completion())
                    {
                        select_state(eStateCustom);
                    }
                    else
                    {
                        if (object->Position().distance_to(enemy_pos) > 17.f + m_delta_distance)
                        {
                            select_state(eStateAttack_Steal);
                        }
                    }
                    break;

                case eStateCustom:
                    if (get_state_current()->check_completion())
                    {
                        if (scenes.playing())
                        {
                            return;
                        }

                        scenes.choose(PackScenes::Growl);
                        scenes.take_up();
                        m_time_start_drive_out = Device.dwTimeGlobal;
                        select_state(eStateAttack_ControlFire);
                    }
                    else
                    {
                        if (object->Position().distance_to(enemy_pos) > 11.f + m_delta_distance)
                        {
                            select_state(eStateAttack_AttackHidden);
                            m_drive_out = false;
                        }
                    }
                    break;

                case eStateAttack_ControlFire:
                    if (object->Position().distance_to(enemy_pos) > 7.f + m_delta_distance ||
                        Device.dwTimeGlobal - m_time_start_drive_out > scenes.drive_out_time)
                    {
                        if (scenes.playing())
                        {
                            scenes.stop();
                        }

                        if (Device.dwTimeGlobal - m_time_start_drive_out > scenes.drive_out_time)
                        {
                            m_drive_out = true;
                        }

                        select_state(eStateCustom);
                    }
                    else
                    {
                        if (scenes.playing())
                        {
                            return;
                        }

                        scenes.choose(PackScenes::Growl);
                        scenes.take_up();
                        select_state(eStateAttack_ControlFire);
                    }
                    break;

                default: select_state(eStateAttack_Steal); break;
                }
            }
        }
    }

    // clear behinder var if not melee state selected
    if (current_substate != eStateAttack_Melee)
    {
        m_time_start_check_behinder = 0;
    }

    get_state_current()->execute();

    prev_substate = current_substate;

    // Notify squad
    if (squad)
    {
        SMemberGoal goal;

        goal.type = MG_AttackEnemy;
        goal.entity = const_cast<CEntityAlive*>(object->EnemyMan.get_enemy());

        squad->UpdateGoal(object, goal);
    }
}

bool CStateGroupAttack::check_home_point()
{

    if (prev_substate != eStateAttack_MoveToHomePoint)
    {
        if (get_state(eStateAttack_MoveToHomePoint)->check_start_conditions())
        {
            return true;
        }
    }
    else
    {
        if (!get_state(eStateAttack_MoveToHomePoint)->check_completion())
        {
            return true;
        }
    }

    return false;
}

void CStateGroupAttack::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateAttack_Steal)
    {
        SStateDataMoveToPointEx data;

        data.vertex = 0;
        data.point = object->EnemyMan.known_position();
        data.action.action = ACT_RUN;
        data.action.time_out = 0; // do not use time out
        data.completion_dist = 15.f + m_delta_distance; // get exactly to the point
        data.time_to_rebuild = object->get_attack_rebuild_time();
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Aggressive;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateAttack_AttackHidden)
    {
        SStateDataMoveToPointEx data;

        data.vertex = 0;
        data.point = object->EnemyMan.known_position();
        data.action.action = ACT_WALK_FWD;
        data.action.time_out = 0; // do not use time out
        data.completion_dist = 10.f + m_delta_distance; // get exactly to the point
        data.time_to_rebuild = object->get_attack_rebuild_time();
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Aggressive;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateCustom)
    {
        SStateDataMoveToPointEx data;

        data.vertex = 0;
        data.point = object->EnemyMan.known_position();
        data.action.action = ACT_HOME_WALK_GROWL;
        data.action.time_out = 0; // do not use time out

        if (m_drive_out)
        {
            data.completion_dist = 1.f; // get exactly to the point
        }
        else
        {
            data.completion_dist = 6.f + m_delta_distance; // get exactly to the point
        }
        data.time_to_rebuild = object->get_attack_rebuild_time();
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Aggressive;
        data.action.sound_type = MonsterSound::eMonsterSoundThreaten;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateAttack_RunAway)
    {
        SStateHideFromPoint data;
        data.point = object->EnemyMan.known_position();
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Aggressive;
        data.distance = 20.f;
        data.action.action = ACT_RUN;
        data.action.sound_type = MonsterSound::eMonsterSoundAggressive;
        data.action.sound_delay = object->db().m_dwAttackSndDelay;
        data.action.time_out = 5000;

        state->configure(data);

        return;
    }
}

static constexpr TTime behinder_check_time = 2000; // ms
static constexpr TTime behinder_time = 3000; // ms
static constexpr float behinder_angle = 2 * PI_DIV_3;
static constexpr float behinder_angle_kept = PI_DIV_2;

bool CStateGroupAttack::check_behinder()
{
    // if we are not in behinder state
    if (m_time_start_behinder == 0)
    {
        // check if we can start behinder

        // - check if we start checking
        if (m_time_start_check_behinder == 0)
        {
            // - check if object is behind
            if (!object->control().direction().is_face_target(
                    object->EnemyMan.known_position(), behinder_angle))
            {
                m_time_start_check_behinder = time();
            }
        }
        else
        {
            // if we already in check mode

            // - check if object is not behind (break checker)
            if (object->control().direction().is_face_target(
                object->EnemyMan.get_enemy(), behinder_angle_kept))
            {
                m_time_start_check_behinder = 0;
            }

            // check if time is not out
            if (m_time_start_check_behinder + behinder_check_time > time())
                return false;

            m_time_start_behinder = time();
            m_time_start_check_behinder = 0;
        }
    }

    // if we are not in behinder state

    if (m_time_start_behinder != 0)
    {
        if (m_time_start_behinder + behinder_time > time())
            return true;
        else
            m_time_start_behinder = 0;
    }

    return false;
}
