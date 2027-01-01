#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_hear_danger_sound.h"
#include "creature/ai/monsters/states/state_hide_from_point.h"
#include "creature/ai/monsters/states/state_look_unprotected_area.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "creature/ai/monsters/states/monster_state_home_point_danger.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/monster_sound_memory.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
struct HearingDanger
{
    float runs_away;
    u32 stands_scared;
    void Read(const Tuning::Section& in)
    {
        in(runs_away, "runs_away");
        in(stands_scared, "stands_scared");
    }
};
const Tuning::Table<HearingDanger> g_hearing_danger{"engine_monster_hearing_danger"};
} // namespace

std::span<const StateNode> CStateMonsterHearDangerousSound::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterHideFromPoint>(eStateHearDangerousSound_Hide),
        state_node<CStateMonsterLookToUnprotectedArea>(eStateHearDangerousSound_FaceOpenPlace),
        state_node<CStateMonsterCustomAction>(eStateHearDangerousSound_StandScared),
        state_node<CStateMonsterDangerMoveToHomePoint>(eStateHearDangerousSound_Home),
    };
    return nodes;
}

void CStateMonsterHearDangerousSound::reselect_state()
{
    if (get_state(eStateHearDangerousSound_Home)->check_start_conditions())
    {
        select_state(eStateHearDangerousSound_Home);
        return;
    }

    if (prev_substate == u32(-1))
    {
        select_state(eStateHearDangerousSound_Hide);
        return;
    }

    if (prev_substate == eStateHearDangerousSound_Hide)
    {
        select_state(eStateHearDangerousSound_FaceOpenPlace);
        return;
    }

    select_state(eStateHearDangerousSound_StandScared);
}

void CStateMonsterHearDangerousSound::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateHearDangerousSound_Hide)
    {
        SStateHideFromPoint data;

        Fvector run_away_point;
        Fvector dir;
        dir.sub(object->Position(), object->SoundMemory.GetSound().position);
        dir.normalize_safe();
        run_away_point.mad(object->Position(), dir, 1.f);

        data.point = run_away_point;
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Aggressive;
        data.distance = g_hearing_danger->runs_away;
        data.action.action = ACT_RUN;
        data.action.sound_type = (u32)MonsterSound::eMonsterSoundDummy;
        data.action.sound_delay = object->db().m_dwAttackSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateHearDangerousSound_FaceOpenPlace)
    {
        SStateDataAction data;
        data.action = ACT_STAND_IDLE;
        data.spec_params = ASP_STAND_SCARED;
        data.time_out = g_hearing_danger->stands_scared;
        data.sound_type = (u32)MonsterSound::eMonsterSoundDummy;
        data.sound_delay = object->db().m_dwAttackSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateHearDangerousSound_StandScared)
    {
        SStateDataAction data;
        data.action = ACT_STAND_IDLE;
        data.spec_params = ASP_STAND_SCARED;
        data.sound_type = (u32)MonsterSound::eMonsterSoundDummy;
        data.sound_delay = object->db().m_dwAttackSndDelay;

        state->configure(data);

        return;
    }
}
