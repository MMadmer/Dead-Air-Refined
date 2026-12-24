#include "StdAfx.h"
#include "controller.h"
#include "controller_brain.h"
#include "controller_state_attack.h"

#include "ai/monsters/brain_rows.h"
#include "ai/monsters/states/monster_state_eat.h"
#include "ai/monsters/states/monster_state_hear_danger_sound.h"
#include "ai/monsters/states/monster_state_hear_int_sound.h"
#include "ai/monsters/states/monster_state_hitted.h"
#include "ai/monsters/states/monster_state_panic.h"
#include "ai/monsters/states/monster_state_rest.h"

static std::span<const StateNode> controller_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterPanic>(eStatePanic),
        state_node<CStateControllerAttack>(eStateAttack),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterHearDangerousSound>(eStateHearDangerousSound),
        state_node<CStateMonsterHitted>(eStateHitted),
    };
    return nodes;
}

static const BrainKind controller_kind{"controller", controller_states, BrainRows::controller};

CControllerBrain::CControllerBrain(CController* monster) : inherited(monster, controller_kind), object(monster) {}

void CControllerBrain::reinit()
{
    inherited::reinit();
    object->set_mental_state(CController::eStateIdle);
}

bool CControllerBrain::check_control_start_conditions(ControlCom::EControlType) { return false; }
