#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_hear_int_sound.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/states/state_custom_action_look.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/monster_sound_memory.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_ways.h"
#include "xrCore/Tuning.h"

namespace
{
struct HearingInterest
{
    float there_within;
    void Read(const Tuning::Section& in)
    {
        in(there_within, "there_within");
    }
};
const Tuning::Table<HearingInterest> g_hearing_interest{"engine_monster_hearing_interest"};
} // namespace

std::span<const StateNode> CStateMonsterHearInterestingSound::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterMoveToPoint>(eStateHearInterestingSound_MoveToDest),
        state_node<CStateMonsterCustomActionLook>(eStateHearInterestingSound_LookAround),
    };
    return nodes;
}

void CStateMonsterHearInterestingSound::reselect_state()
{
    if (prev_substate == u32(-1))
    {
        if (get_state(eStateHearInterestingSound_MoveToDest)->check_start_conditions())
            select_state(eStateHearInterestingSound_MoveToDest);
        else
            select_state(eStateHearInterestingSound_LookAround);
        return;
    }

    select_state(eStateHearInterestingSound_LookAround);
}

void CStateMonsterHearInterestingSound::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateHearInterestingSound_MoveToDest)
    {
        SStateDataMoveToPoint data;
        data.point = get_target_position();
        data.vertex = u32(-1);
        data.action.action = ACT_WALK_FWD;
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Calm;
        data.completion_dist = g_hearing_interest->there_within;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateHearInterestingSound_LookAround)
    {
        SStateDataActionLook data;
        data.action = ACT_LOOK_AROUND;
        data.sound_type = MonsterSound::eMonsterSoundIdle;
        data.sound_delay = object->db().m_dwIdleSndDelay;

        Fvector dir;
        object->CoverMan->less_cover_direction(dir);
        data.point.mad(object->Position(), dir, g_monster_ways->looks_ahead);

        state->configure(data);

        return;
    }
}

Fvector CStateMonsterHearInterestingSound::get_target_position()
{
    Fvector snd_pos = object->SoundMemory.GetSound().position;
    if (!object->Home->has_home())
        return snd_pos;

    if (object->Home->at_home(snd_pos))
        return snd_pos;

    return ai().level_graph().vertex_position(object->Home->get_place());
}
