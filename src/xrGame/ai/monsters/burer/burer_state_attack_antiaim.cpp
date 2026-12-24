#include "StdAfx.h"
#include "ai/monsters/burer/burer_state_attack_antiaim.h"
#include "ai/monsters/state_monster.h"
#include "ai/monsters/anti_aim_ability.h"

void CStateBurerAntiAim::initialize()
{
    inherited::initialize();
    m_allow_anti_aim = true;
    object->control().activate(ControlCom::eAntiAim);
    m_allow_anti_aim = false;

    VERIFY(object->get_anti_aim()->is_active());
}

void CStateBurerAntiAim::execute()
{
    face_enemy();
    object->set_action(ACT_STAND_IDLE);
}

bool CStateBurerAntiAim::check_start_conditions()
{
    anti_aim_ability* const ability = object->get_anti_aim();
    return ability && ability->check_start_condition();
}

bool CStateBurerAntiAim::check_completion()
{
    if (!object->get_anti_aim()->is_active())
    {
        return true;
    }

    return false;
}
