#include "StdAfx.h"
#include "ai/monsters/group_states/group_state_rest.h"
#include "ai/monsters/state_monster.h"
#include "ai/monsters/dog/dog.h"
#include "ai/monsters/states/monster_state_rest_sleep.h"
#include "ai/monsters/states/state_move_to_restrictor.h"
#include "ai/monsters/anomaly_detector.h"
#include "ai/monsters/states/monster_state_home_point_rest.h"
#include "ai/monsters/states/monster_state_smart_terrain_task.h"
#include "group_state_rest_idle.h"
#include "group_state_custom.h"

std::span<const StateNode> CStateGroupRest::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRestSleep>(eStateRest_Sleep),
        state_node<CStateMonsterMoveToRestrictor>(eStateCustomMoveToRestrictor),
        state_node<CStateMonsterRestMoveToHomePoint>(eStateRest_MoveToHomePoint),
        state_node<CStateMonsterSmartTerrainTask>(eStateSmartTerrainTask),
        state_node<CStateGroupRestIdle>(eStateRest_Idle),
        state_node<CStateCustomGroup>(eStateCustom),
    };
    return nodes;
}

void CStateGroupRest::initialize()
{
    inherited::initialize();
    time_for_sleep = 0;
    time_for_life = time() + object->m_min_life_time + Random.randI(10) * object->m_min_life_time;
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
            else
            {
                // check squad behaviour
                if (object->saved_state == eStateRest_Sleep)
                {
                    switch (object->get_number_animation())
                    {
                    case u32(8):object->set_current_animation(13); break;
                    case u32(14): object->set_current_animation(12); break;
                    case u32(12):
                        object->set_current_animation(7);
                        object->saved_state = u32(-1);
                        break;
                    default: break;
                    }
                    if (object->b_state_check)
                    {
                        object->b_state_check = false;
                        select_state(eStateCustom);
                        get_state_current()->execute();
                        prev_substate = current_substate;
                        return;
                    }
                }
                if (time() < time_for_sleep && object->saved_state == eStateRest_Sleep &&
                    object->get_number_animation() == u32(13))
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
                        time_for_life = time() + object->m_min_life_time + Random.randI(10) * object->m_min_life_time;
                        object->set_current_animation(14);
                        select_state(eStateCustom);
                        object->b_state_check = false;
                        get_state_current()->execute();
                        prev_substate = current_substate;
                        return;
                    }
                }
                if (!use_to_do)
                {
                    if (time() > time_for_life && object->Home->at_min_home(object->Position()))
                    {
                        object->set_current_animation(8);
                        select_state(eStateCustom);
                        object->saved_state = eStateRest_Sleep;
                        time_for_sleep = time() + object->m_min_sleep_time + Random.randI(5) * object->m_min_sleep_time;
                        use_to_do = true;
                        object->b_state_check = false;
                        get_state_current()->execute();
                        prev_substate = current_substate;
                        return;
                    }
                    else
                    {
                        if (object->saved_state != eStateRest_Sleep && prev_substate == eStateCustom &&
                            object->get_number_animation() >= u32(8) && object->get_number_animation() < u32(12))
                        {
                            object->set_current_animation(object->get_number_animation() + u32(1));
                            select_state(eStateCustom);
                            object->b_state_check = false;
                            get_state_current()->execute();
                            prev_substate = current_substate;
                            return;
                        }
                        if (object->b_state_check)
                        {
                            select_state(eStateCustom);
                            object->b_state_check = false;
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
