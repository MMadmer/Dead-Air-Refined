#include "StdAfx.h"
#include "bloodsucker.h"
#include "bloodsucker_brain.h"
#include "bloodsucker_state_capture_jump.h"
#include "bloodsucker_vampire_execute.h"

#include "ai/monsters/ai_monster_squad.h"
#include "ai/monsters/ai_monster_squad_manager.h"
#include "ai/monsters/brain_rows.h"
#include "ai/monsters/states/monster_state_attack.h"
#include "ai/monsters/states/monster_state_eat.h"
#include "ai/monsters/states/monster_state_hear_danger_sound.h"
#include "ai/monsters/states/monster_state_hear_int_sound.h"
#include "ai/monsters/states/monster_state_hitted.h"
#include "ai/monsters/states/monster_state_panic.h"
#include "ai/monsters/states/monster_state_rest.h"
#include "CharacterPhysicsSupport.h"
#include "Include/xrRender/Kinematics.h"
#include "PHMovementControl.h"
#include "xrPhysics/IPHCapture.h"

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

static const BrainKind bloodsucker_kind{"bloodsucker", bloodsucker_states, BrainRows::bloodsucker};

CBloodsuckerBrain::CBloodsuckerBrain(CAI_Bloodsucker* monster) : inherited(monster, bloodsucker_kind), object(monster)
{
}

void CBloodsuckerBrain::execute()
{
    const bool drags = object->is_drag_anim_jump();
    inherited::execute();
    if (drags)
        drag_prey();
}

bool CBloodsuckerBrain::holds(const Skills::Condition& condition)
{
    switch (condition.word)
    {
    case Skills::Word::drags: return object->is_drag_anim_jump();
    case Skills::Word::busy: return object->is_animated();
    default: return inherited::holds(condition);
    }
}

void CBloodsuckerBrain::drag_prey()
{
    CEntityAlive* const prey = object->m_cob;
    if (!prey)
        return;

    IKinematics* const kinematics = smart_cast<IKinematics*>(prey->Visual());
    if (!kinematics)
        return;

    if (CMonsterSquad* squad = monster_squad().get_squad(object))
        squad->hold_corpse(object, prey);

    CPHMovementControl* const movement = object->character_physics_support()->movement();
    movement->PHCaptureObject(prey, kinematics->LL_BoneID(object->m_str_cel));
    IPHCapture* const capture = movement->PHCapture();
    if (capture && !capture->Failed() && object->is_animated())
        object->start_drag();
}
