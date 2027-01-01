#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_rest.h"
#include "creature/ai/monsters/states/monster_state_rest_sleep.h"
#include "creature/ai/monsters/states/state_move_to_restrictor.h"
#include "creature/ai/monsters/anomaly_detector.h"
#include "creature/ai/monsters/states/monster_state_home_point_rest.h"
#include "creature/ai/monsters/states/monster_state_rest_round.h"
#include "creature/ai/monsters/states/monster_state_smart_terrain_task.h"
#include "creature/ai/monsters/group_states/group_state_rest_idle.h"
#include "creature/ai/monsters/group_states/group_state_custom.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/parts/pack_life.h"
#include "creature/ai/monsters/parts/pack_scenes.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "level/da_ai.h"
#include "object/GameObject.h"

std::span<const StateNode> CStateGroupRest::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRestSleep>(eStateRest_Sleep),
        state_node<CStateMonsterMoveToRestrictor>(eStateCustomMoveToRestrictor),
        state_node<CStateMonsterRestMoveToHomePoint>(eStateRest_MoveToHomePoint),
        state_node<CStateMonsterSmartTerrainTask>(eStateSmartTerrainTask),
        state_node<CStateGroupRestIdle>(eStateRest_Idle),
        state_node<CStateCustomGroup>(eStateCustom),
        state_node<CStateMonsterRestRound>(eStateRest_Round),
    };
    return nodes;
}

void CStateGroupRest::initialize()
{
    inherited::initialize();
    time_for_sleep = 0;
    time_for_life = time() + scenes.min_life_time + Random.randI(g_pack_life->wakes_more) * scenes.min_life_time;
    object->anomaly_detector().activate();
}

void CStateGroupRest::finalize()
{
    inherited::finalize();

    object->anomaly_detector().deactivate();
}

void CStateGroupRest::critical_finalize()
{
    inherited::critical_finalize();

    object->anomaly_detector().deactivate();
}

bool CStateGroupRest::goes_round()
{
    if (!DaAi::feature(DaAi::Feature::social))
        return false;
    CState* const round = get_state(eStateRest_Round);
    if (prev_substate == eStateRest_Round)
        return !round->check_completion();
    // One that lies down to sleep sleeps itself out first.
    if (prev_substate == eStateRest_Sleep || scenes.state_to_resume == eStateRest_Sleep ||
        !round->check_start_conditions())
        return false;
    if (scenes.playing())
        scenes.stop();
    return true;
}

void CStateGroupRest::execute()
{
    // check alife control

    bool captured_by_smart_terrain = false;

    if (prev_substate == eStateSmartTerrainTask)
    {
        if (!get_state(eStateSmartTerrainTask)->check_completion())
            captured_by_smart_terrain = true;
    }
    else if (get_state(eStateSmartTerrainTask)->check_start_conditions())
        captured_by_smart_terrain = true;

    if (captured_by_smart_terrain)
        select_state(eStateSmartTerrainTask);
    else
    {
        // check restrictions
        bool move_to_restrictor = false;

        if (prev_substate == eStateCustomMoveToRestrictor)
        {
            if (!get_state(eStateCustomMoveToRestrictor)->check_completion())
                move_to_restrictor = true;
        }
        else if (get_state(eStateCustomMoveToRestrictor)->check_start_conditions())
            move_to_restrictor = true;

        if (move_to_restrictor)
            select_state(eStateCustomMoveToRestrictor);
        else
        {
            // check home point
            bool move_to_home_point = false;

            if (prev_substate == eStateRest_MoveToHomePoint)
            {
                if (!get_state(eStateRest_MoveToHomePoint)->check_completion())
                    move_to_home_point = true;
            }
            else if (get_state(eStateRest_MoveToHomePoint)->check_start_conditions())
                move_to_home_point = true;

            if (move_to_home_point)
                select_state(eStateRest_MoveToHomePoint);
            else if (goes_round())
                select_state(eStateRest_Round);
            else
            {
                // check squad behaviour
                if (scenes.state_to_resume == eStateRest_Sleep)
                {
                    switch (scenes.scene())
                    {
                    case PackScenes::SitDown:scenes.choose(PackScenes::LieDown); break;
                    case PackScenes::SitUp: scenes.choose(PackScenes::StandUp); break;
                    case PackScenes::StandUp:
                        scenes.choose(PackScenes::Shake);
                        scenes.state_to_resume = u32(-1);
                        break;
                    default: break;
                    }
                    if (scenes.chosen())
                    {
                        scenes.take_up();
                        select_state(eStateCustom);
                        get_state_current()->execute();
                        prev_substate = current_substate;
                        return;
                    }
                }
                if (time() < time_for_sleep && scenes.state_to_resume == eStateRest_Sleep &&
                    scenes.scene() == PackScenes::LieDown)
                {
                    select_state(eStateRest_Sleep);
                    get_state_current()->execute();
                    prev_substate = current_substate;
                    return;
                }
                bool use_to_do = false;
                if (prev_substate == eStateRest_Sleep)
                {
                    if (time() <= time_for_sleep)
                    {
                        use_to_do = true;
                    }
                    else
                    {
                        time_for_life =
                            time() + scenes.min_life_time +
                            Random.randI(g_pack_life->wakes_more) * scenes.min_life_time;
                        scenes.choose(PackScenes::SitUp);
                        select_state(eStateCustom);
                        scenes.take_up();
                        get_state_current()->execute();
                        prev_substate = current_substate;
                        return;
                    }
                }
                if (!use_to_do)
                {
                    if (time() > time_for_life && object->Home->at_min_home(object->Position()))
                    {
                        scenes.choose(PackScenes::SitDown);
                        select_state(eStateCustom);
                        scenes.state_to_resume = eStateRest_Sleep;
                        time_for_sleep =
                            time() + scenes.min_sleep_time +
                            Random.randI(g_pack_life->sleeps_more) * scenes.min_sleep_time;
                        use_to_do = true;
                        scenes.take_up();
                        get_state_current()->execute();
                        prev_substate = current_substate;
                        return;
                    }
                    else
                    {
                        if (scenes.state_to_resume != eStateRest_Sleep && prev_substate == eStateCustom &&
                            scenes.scene() >= PackScenes::SitDown && scenes.scene() < PackScenes::StandUp)
                        {
                            scenes.choose(PackScenes::Scene(scenes.scene() + 1));
                            select_state(eStateCustom);
                            scenes.take_up();
                            get_state_current()->execute();
                            prev_substate = current_substate;
                            return;
                        }
                        if (scenes.chosen())
                        {
                            select_state(eStateCustom);
                            scenes.take_up();
                        }
                        else
                        {
                            select_state(eStateRest_Idle);
                        }
                    }
                }
            }
        }
    }

    get_state_current()->execute();
    prev_substate = current_substate;
}
