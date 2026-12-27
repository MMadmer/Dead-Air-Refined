#include "StdAfx.h"
#include "creature/ai/monsters/bloodsucker/bloodsucker_brain.h"
#include "creature/ai/monsters/bloodsucker/bloodsucker_state_capture_jump.h"
#include "creature/ai/monsters/bloodsucker/bloodsucker_vampire_execute.h"

#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/brain_rows.h"
#include "creature/ai/monsters/parts/carry_off.h"
#include "creature/ai/monsters/states/monster_state_attack.h"
#include "creature/ai/monsters/states/monster_state_eat.h"
#include "creature/ai/monsters/states/monster_state_hear_danger_sound.h"
#include "creature/ai/monsters/states/monster_state_hear_int_sound.h"
#include "creature/ai/monsters/states/monster_state_hitted.h"
#include "creature/ai/monsters/states/monster_state_panic.h"
#include "creature/ai/monsters/states/monster_state_rest.h"
#include "creature/ai/monsters/skills.h"
#include "creature/ai/monsters/state_choice.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"

static std::span<const StateNode> bloodsucker_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterPanic>(eStatePanic),
        state_node<CStateMonsterAttack>(eStateAttack),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterHearDangerousSound>(eStateHearDangerousSound),
        state_node<CStateMonsterHitted>(eStateHitted),
        state_node<CStateCaptureJumpBloodsucker>(eStateCustom),
        state_node<CStateBloodsuckerVampireExecute>(eStateVampire_Execute),
    };
    return nodes;
}

static const BrainKind bloodsucker_kind{
    "bloodsucker", bloodsucker_states, BrainRows::bloodsucker, false, BrainRows::round_of_night};

CBloodsuckerBrain::CBloodsuckerBrain(CBaseMonster* monster)
    : inherited(monster, bloodsucker_kind), m_carries(monster->part<CarryOff>())
{
}

void CBloodsuckerBrain::execute()
{
    const bool drags = m_carries && m_carries->sent();
    inherited::execute();
    if (drags)
        m_carries->drag();
}

bool CBloodsuckerBrain::holds(const Skills::Condition& condition)
{
    switch (condition.word)
    {
    case Skills::Word::drags: return m_carries && m_carries->sent();
    case Skills::Word::busy: return m_carries && m_carries->busy();
    default: return inherited::holds(condition);
    }
}
