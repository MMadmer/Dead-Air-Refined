#include "StdAfx.h"
#include "ai/monsters/states/monster_state_controlled.h"
#include "ai/monsters/controlled_entity.h"
#include "ai/monsters/state_monster.h"
#include "monster_state_controlled_attack.h"
#include "monster_state_controlled_follow.h"

std::span<const StateNode> CStateMonsterControlled::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterControlledAttack>(eStateControlled_Attack),
        state_node<CStateMonsterControlledFollow>(eStateControlled_Follow),
    };
    return nodes;
}

void CStateMonsterControlled::execute()
{
    SControlledInfo& order = object->m_controlled->get_data();
    switch (order.m_task)
    {
    case eTaskFollow: select_state(eStateControlled_Follow); break;
    case eTaskAttack:
    {
        const CEntity* enemy = order.m_object;
        if (!enemy || enemy->getDestroy() || !enemy->g_Alive())
        {
            order.m_object = object->m_controlled->get_controller();
            select_state(eStateControlled_Follow);
        }
        else
            select_state(eStateControlled_Attack);
        break;
    }
    default: NODEFAULT;
    }

    get_state_current()->execute();

    prev_substate = current_substate;
}
