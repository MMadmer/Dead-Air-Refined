#include "StdAfx.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/monster_brain.h"
#include "xrPhysics/PhysicsShell.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrEngine/ObjectRef.h"
#include "creature/ai/monsters/monsters_chase.h"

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
        if (magnitude(self_to_enemy) > g_monsters_chase->turns_beyond)
        {
            float dir_yaw = drive().to_level(direction).getH();
            float yaw_target = drive().to_level(self_to_enemy).getH();

            float angle_diff = angle_difference(yaw_target, dir_yaw);

            const Fvector2& turns = g_monsters_chase->turns_between;
            if ((angle_diff > deg2rad(turns.x)) && (angle_diff < deg2rad(turns.y)))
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
        else if (state == eStateRest_Place_Go)
            goal.type = MG_WalkGraph;
        // A round between two of its states goes by its own name.
        else if (state >= eStateRest_Round && state <= eStateRest_Place_Stay)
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
