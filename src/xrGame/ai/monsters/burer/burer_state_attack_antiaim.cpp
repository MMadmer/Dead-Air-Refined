#include "StdAfx.h"
#include "ai/monsters/burer/burer_state_attack_antiaim.h"
#include "ai/monsters/anti_aim_ability.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/control_com_defs.h"
#include "ai/monsters/control_combase.h"
#include "ai/monsters/control_manager.h"
#include "ai/monsters/state.h"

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
