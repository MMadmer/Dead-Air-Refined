#include "StdAfx.h"
#include "base_monster.h"
#include "ai/monsters/ai_monster_squad.h"
#include "ai/monsters/ai_monster_squad_manager.h"
#include "ai/monsters/monster_brain.h"
#include "xrPhysics/PhysicsShell.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/ai_monster_utils.h"
#include "ai/monsters/control_manager.h"
#include "ai/monsters/control_path_builder.h"
#include "ai/monsters/creature_part.h"
#include "ai/monsters/monster_enemy_manager.h"
#include "ai/monsters/state.h"
#include "ai/monsters/state_defs.h"
#include "creature_drive.h"
#include "CustomMonster.h"
#include "Entity.h"
#include "entity_alive.h"
#include "GameObject.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/Feel_Touch.h"

void CBaseMonster::Think()
{
    if (!g_Alive() || getDestroy())
        return;
    if (!std::ranges::all_of(m_parts, [](const auto& part) { return part->thinks(); }))
        return;

    // Инициализировать
    for (const auto& part : m_parts)
        part->begin_think();
    anim().ScheduledInit();

    // Обновить память
    UpdateMemory();
    update_enemy_accessible_and_at_home_info();

    // Обновить сквад
    monster_squad().update(this);

    // Запустить FSM
    update_fsm();

    for (const auto& part : m_parts)
        part->think();
}

void CBaseMonster::update_fsm()
{
    Brain->update();

    // завершить обработку установленных в FSM параметров
    post_fsm_update();

    TranslateActionToPathParams();

    // информировать squad о своих целях
    squad_notify();

#ifdef DEBUG
    debug_fsm();
#endif
}

void CBaseMonster::post_fsm_update()
{
    if (!EnemyMan.get_enemy())
        return;

    EMonsterState state = Brain->get_state_type();

    // Look at enemy while running
    m_bRunTurnLeft = m_bRunTurnRight = false;

    Fvector direction;
    if (is_state(state, eStateAttack) && control().path_builder().is_moving_on_path() && drive().goes_to(direction))
    {
        Fvector const self_to_enemy = Fvector().sub(EnemyMan.known_position(), Position());
        if (magnitude(self_to_enemy) > 3.f)
        {
            float dir_yaw = drive().to_level(direction).getH();
            float yaw_target = drive().to_level(self_to_enemy).getH();

            float angle_diff = angle_difference(yaw_target, dir_yaw);

            if ((angle_diff > PI_DIV_3) && (angle_diff < 5 * PI_DIV_6))
            {
                if (from_right(dir_yaw, yaw_target))
                    m_bRunTurnRight = true;
                else
                    m_bRunTurnLeft = true;
            }
        }
    }
}

void CBaseMonster::squad_notify()
{
    CMonsterSquad* squad = monster_squad().get_squad(this);
    SMemberGoal goal;

    EMonsterState state = Brain->get_state_type();

    if (is_state(state, eStateAttack))
    {
        goal.type = MG_AttackEnemy;
        goal.entity = const_cast<CEntityAlive*>(EnemyMan.get_enemy());
    }
    else if (is_state(state, eStateRest))
    {
        goal.entity = squad->GetLeader();

        if (state == eStateRest_Idle)
            goal.type = MG_Rest;
        else if (state == eStateRest_WalkGraphPoint)
            goal.type = MG_WalkGraph;
        else if (state == eStateRest_MoveToHomePoint)
            goal.type = MG_WalkGraph;
        else if (state == eStateCustomMoveToRestrictor)
            goal.type = MG_WalkGraph;
        else if (state == eStateRest_WalkToCover)
            goal.type = MG_WalkGraph;
        else if (state == eStateRest_LookOpenPlace)
            goal.type = MG_Rest;
        else
            goal.entity = nullptr;
    }
    else if (is_state(state, eStateSquad))
    {
        goal.type = MG_Rest;
        goal.entity = squad->GetLeader();
    }

    squad->UpdateGoal(this, goal);
}
