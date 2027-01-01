#include "StdAfx.h"
#include "creature/ai/monsters/burer/burer_state_attack.h"
#include "creature/ai/monsters/states/monster_state_attack_run.h"
#include "creature/ai/monsters/burer/burer_state_attack_tele.h"
#include "creature/ai/monsters/burer/burer_state_attack_gravi.h"
#include "creature/ai/monsters/burer/burer_state_attack_shield.h"
#include "creature/ai/monsters/burer/burer_state_attack_melee.h"
#include "creature/ai/monsters/states/state_look_point.h"
#include "creature/ai/monsters/states/state_move_to_restrictor.h"
#include "creature/ai/monsters/burer/burer_state_attack_run_around.h"
#include "creature/ai/monsters/burer/burer_state_attack_antiaim.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "object/entity_alive.h"
#include "object/EntityCondition.h"
#include "object/GameObject.h"
#include "xrEngine/ObjectRef.h"
#include "xrCore/Tuning.h"

namespace
{
struct BurerRules
{
    float runaway_distance, normal_distance;
    u32 runaway_again;
    float hurt_by, turns_from;
    void Read(const Tuning::Section& in)
    {
        in(runaway_distance, "runaway_distance");
        in(normal_distance, "normal_distance");
        in(runaway_again, "runaway_again");
        in(hurt_by, "hurt_by");
        in(turns_from, "turns_from");
    }
};
const Tuning::Table<BurerRules> g_burer{"engine_burer"};
} // namespace

std::span<const StateNode> CStateBurerAttack::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateBurerAttackTele>(eStateBurerAttack_Tele),
        state_node<CStateBurerAttackGravi>(eStateBurerAttack_Gravi),
        state_node<CStateBurerAttackMelee>(eStateBurerAttack_Melee),
        state_node<CStateMonsterLookToPoint>(eStateBurerAttack_FaceEnemy),
        state_node<CStateBurerAttackRunAround>(eStateBurerAttack_RunAround),
        state_node<CStateBurerShield>(eStateBurerAttack_Shield),
        state_node<CStateBurerAntiAim>(eStateBurerAttack_AntiAim),
        state_node<CStateMonsterAttackRun>(eStateAttack_Run),
        state_node<CStateMonsterMoveToRestrictor>(eStateCustomMoveToRestrictor),
    };
    return nodes;
}

CStateBurerAttack::CStateBurerAttack(CBaseMonster* monster) : inherited(monster)
{
    const shared_str section = monster->cNameSect();
    m_runaway_distance = pSettings->read_if_exists<float>(section, "runaway_distance", g_burer->runaway_distance);
    m_normal_distance = pSettings->read_if_exists<float>(section, "normal_distance", g_burer->normal_distance);
}

void CBurerState::face_enemy()
{
    if (!object->EnemyMan.get_enemy())
        return;

    const Fvector enemy = object->EnemyMan.known_position();
    if (angle_between_vectors(enemy - object->Position(), object->Direction()) >= deg2rad(g_burer->turns_from))
        object->dir().face_target(enemy);
    object->set_action(ACT_STAND_IDLE);
}

void CStateBurerAttack::initialize()
{
    inherited::initialize();

    m_last_health = object->conditions().GetHealth();
    m_lost_delta_health = false;
    m_next_runaway_allowed_tick = 0;
    m_allow_anti_aim = false;
    m_wait_state_end = false;
}

void CStateBurerAttack::execute()
{
    CEntityAlive* enemy = const_cast<CEntityAlive*>(object->EnemyMan.get_enemy());

    // Notify squad
    CMonsterSquad* squad = monster_squad().get_squad(object);
    if (squad)
    {
        SMemberGoal goal;
        goal.type = MG_AttackEnemy;
        goal.entity = enemy;
        squad->UpdateGoal(object, goal);
    }

    if (object->anim().has_override_animation())
    {
        object->anim().clear_override_animation();
    }

    if (object->conditions().GetHealth() <= m_last_health - g_burer->hurt_by)
    {
        m_last_health = object->conditions().GetHealth();
        m_lost_delta_health = true;
    }

    if (m_wait_state_end)
    {
        if (get_state_current()->check_completion())
        {
            m_wait_state_end = false;
            // Set a dummy state to workaround getting stuck in a state
            // if the cooldown is set to small enough value.
            select_state(eStateBurerAttack_FaceEnemy);
        }
        else
        {
            get_state_current()->execute();
            prev_substate = current_substate;
            return;
        }
    }

    // a state missing from the map now comes back null - "not ready" is the honest answer
    const auto state_ready = [this](u32 state_id) -> bool {
        auto* const st = get_state(state_id);
        return st ? st->check_start_conditions() : false;
    };

    m_allow_anti_aim = true;
    bool const anti_aim_ready = state_ready(eStateBurerAttack_AntiAim);
    m_allow_anti_aim = false;

    bool const gravi_ready = state_ready(eStateBurerAttack_Gravi);
    bool const shield_ready = state_ready(eStateBurerAttack_Shield);
    bool const tele_ready = state_ready(eStateBurerAttack_Tele);

    bool selected_state = true;

    if (gravi_ready)
    {
        select_state(eStateBurerAttack_Gravi);
    }
    else if (m_lost_delta_health && shield_ready)
    {
        m_lost_delta_health = false;
        select_state(eStateBurerAttack_Shield);
    }
    else if (anti_aim_ready)
    {
        select_state(eStateBurerAttack_AntiAim);
    }
    else if (tele_ready && current_substate != eStateBurerAttack_RunAround)
    {
        select_state(eStateBurerAttack_Tele);
    }
    else
    {
        selected_state = false;
    }

    if (selected_state)
    {
        get_state_current()->execute();
        m_wait_state_end = true;
        prev_substate = current_substate;
        return;
    }

    Fvector const enemy_pos = object->EnemyMan.known_position();
    Fvector const self_pos = object->Position();
    Fvector const self2enemy = enemy_pos - self_pos;
    float const self2enemy_dist = magnitude(self2enemy);

    bool const in_runaway_range = self2enemy_dist < m_runaway_distance;
    bool const in_normal_range = self2enemy_dist < m_normal_distance;

    if (current_substate == eStateCustomMoveToRestrictor)
    {
        if (!get_state_current()->check_completion())
        {
            get_state_current()->execute();
            prev_substate = current_substate;
            return;
        }
    }

    if (get_state(eStateCustomMoveToRestrictor)->check_start_conditions())
    {
        select_state(eStateCustomMoveToRestrictor);
        get_state_current()->execute();
        prev_substate = current_substate;
        return;
    }

    if (current_substate == eStateBurerAttack_RunAround)
    {
        if (get_state_current()->check_completion())
        {
            if (in_runaway_range)
            {
                m_next_runaway_allowed_tick = xr_current_time() + g_burer->runaway_again;
            }
        }
        else
        {
            get_state_current()->execute();
            prev_substate = current_substate;
            return;
        }
    }

    if (m_lost_delta_health || (in_runaway_range && xr_current_time() > m_next_runaway_allowed_tick))
    {
        m_lost_delta_health = false;
        select_state(eStateBurerAttack_RunAround);
    }
    else if (!in_normal_range)
    {
        select_state(eStateAttack_Run);
    }
    else
    {
        Fvector const self2enemy = enemy_pos - self_pos;
        bool const good_aiming = angle_between_vectors(self2enemy, object->Direction()) < deg2rad(g_burer->turns_from);

        select_state(eStateBurerAttack_FaceEnemy);

        if (!good_aiming)
        {
            bool const rotate_right = object->control().direction().is_from_right(enemy_pos);
            object->anim().set_override_animation(rotate_right ? eAnimStandTurnRight : eAnimStandTurnLeft, 0);
            object->dir().face_target(enemy_pos);
        }

        object->set_action(ACT_STAND_IDLE);
        return;
    }

    get_state_current()->execute();
    prev_substate = current_substate;
}

void CStateBurerAttack::finalize()
{
    if (object->anim().has_override_animation())
    {
        object->anim().clear_override_animation();
    }

    inherited::finalize();
}

void CStateBurerAttack::critical_finalize()
{
    if (object->anim().has_override_animation())
    {
        object->anim().clear_override_animation();
    }

    inherited::critical_finalize();
}

bool CStateBurerAttack::check_control_start_conditions(ControlCom::EControlType type)
{
    if (type == ControlCom::eAntiAim)
    {
        return m_allow_anti_aim;
    }

    return true;
}
