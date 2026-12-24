#include "StdAfx.h"
#include "ai/monsters/group_states/group_state_custom.h"
#include "ai/monsters/state_monster.h"
#include "ai/monsters/states/state_custom_action.h"

std::span<const StateNode> CStateCustomGroup::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterCustomAction>(eStateCustom),
    };
    return nodes;
}

void CStateCustomGroup::execute()
{
    // check alife control
    select_state(eStateCustom);
    scenes.play();

    get_state_current()->execute();
    prev_substate = current_substate;
}
void CStateCustomGroup::setup_substates()
{
    CState* state = get_state_current();
    if (current_substate == eStateCustom)
    {
        SStateDataAction data;

        data.action = ACT_STAND_IDLE;
        data.time_out = 0; // do not use time out
        switch (scenes.scene())
        {
        case PackScenes::Howl: data.sound_type = MonsterSound::eMonsterSoundSteal; break;
        case PackScenes::Growl: data.sound_type = MonsterSound::eMonsterSoundThreaten; break;
        default: data.sound_type = MonsterSound::eMonsterSoundIdle; break;
        }
        data.sound_delay = object->db().m_dwEatSndDelay;
        state->configure(data);

        return;
    }
}

bool CStateCustomGroup::check_completion() { return scenes.begun(); }
