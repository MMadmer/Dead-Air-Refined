#include "StdAfx.h"
#include "burer.h"
#include "burer_brain.h"
#include "burer_state_attack.h"

#include "ai/monsters/brain_rows.h"
#include "ai/monsters/states/monster_state_eat.h"
#include "ai/monsters/states/monster_state_hear_danger_sound.h"
#include "ai/monsters/states/monster_state_hear_int_sound.h"
#include "ai/monsters/states/monster_state_hitted.h"
#include "ai/monsters/states/monster_state_panic.h"
#include "ai/monsters/states/monster_state_rest.h"
#include "ai/monsters/states/state_custom_action.h"

static std::span<const StateNode> burer_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterPanic>(eStatePanic),
        state_node<CStateBurerAttack>(eStateAttack),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterHearDangerousSound>(eStateHearDangerousSound),
        state_node<CStateMonsterHitted>(eStateHitted),
        state_node<CStateMonsterCustomAction>(eStateBurerScanning),
    };
    return nodes;
}

static const BrainKind burer_kind{"burer", burer_states, BrainRows::burer};
static constexpr u32 scan_time = 4000; // ms

CBurerState::CBurerState(CBaseMonster* monster) : inherited(monster), object(static_cast<CBurer*>(monster)) {}

CBurerBrain::CBurerBrain(CBurer* monster) : inherited(monster, burer_kind), object(monster) {}

bool CBurerBrain::holds(const Skills::Condition& condition)
{
    if (condition.word == Skills::Word::scans)
        return object->time_last_scan + scan_time > Device.dwTimeGlobal;
    return inherited::holds(condition);
}

void CBurerBrain::setup_substates()
{
    if (current_substate != eStateBurerScanning)
        return;

    SStateDataAction data;
    data.action = ACT_LOOK_AROUND;
    data.sound_type = MonsterSound::eMonsterSoundIdle;
    data.sound_delay = object->db().m_dwIdleSndDelay;
    get_state_current()->configure(data);
}
