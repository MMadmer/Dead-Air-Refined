#include "StdAfx.h"
#include "creature/ai/monsters/bloodsucker/bloodsucker_state_capture_jump.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"

std::span<const StateNode> CStateCaptureJumpBloodsucker::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterCustomAction>(eStateCustom),
    };
    return nodes;
}

void CStateCaptureJumpBloodsucker::execute()
{
    // check alife control
    select_state(eStateCustom);

    get_state_current()->execute();
    prev_substate = current_substate;
}
void CStateCaptureJumpBloodsucker::setup_substates()
{
    CState* state = get_state_current();
    if (current_substate == eStateCustom)
    {
        SStateDataAction data;

        data.action = ACT_STAND_IDLE;
        data.time_out = 0; // do not use time out
        state->configure(data);

        return;
    }
}
