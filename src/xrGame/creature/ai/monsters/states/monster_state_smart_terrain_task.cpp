#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_smart_terrain_task.h"
#include "alife/alife_simulator.h"
#include "alife/alife_object_registry.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_monster_brain.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "creature/ai/monsters/states/monster_state_smart_terrain_task_graph_walk.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "base/ai_space.h"
#include "alife/alife_simulator_base.h"
#include "alife/alife_smart_terrain_task.h"
#include "object/GameObject.h"
#include "alife/xrServer_Objects_ALife.h"

std::span<const StateNode> CStateMonsterSmartTerrainTask::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterSmartTerrainTaskGraphWalk>(eStateSmartTerrainTaskGamePathWalk),
        state_node<CStateMonsterMoveToPointEx>(eStateSmartTerrainTaskLevelPathWalk),
        state_node<CStateMonsterCustomAction>(eStateSmartTerrainTaskWaitCapture),
    };
    return nodes;
}

void CStateMonsterSmartTerrainTask::initialize()
{
    inherited::initialize();

    // save current task
    CSE_ALifeMonsterAbstract* monster =
        smart_cast<CSE_ALifeMonsterAbstract*>(ai().alife().objects().object(object->ID()));
    VERIFY(monster);
    VERIFY(monster->m_smart_terrain_id != 0xffff);

    m_current_task = monster->brain().smart_terrain().task(monster);
}

bool CStateMonsterSmartTerrainTask::check_start_conditions()
{
    if (!ai().get_alife())
        return false;

    CSE_ALifeMonsterAbstract* monster =
        smart_cast<CSE_ALifeMonsterAbstract*>(ai().alife().objects().object(object->ID()));
    VERIFY(monster);

    CSE_ALifePsyDogPhantom* phantom = smart_cast<CSE_ALifePsyDogPhantom*>(monster);
    if (phantom)
        return false;

    monster->brain().select_task();

    // there is no any available smart terrains
    if (monster->m_smart_terrain_id == 0xffff)
        return false;

    // we dont need to reach task
    if (monster->m_task_reached)
        return false;

    return true;
}

bool CStateMonsterSmartTerrainTask::check_completion()
{
    CSE_ALifeMonsterAbstract* monster =
        smart_cast<CSE_ALifeMonsterAbstract*>(ai().alife().objects().object(object->ID()));
    VERIFY(monster);

    if (monster->m_smart_terrain_id == 0xffff)
        return true;

    // if we already reach the task
    if (monster->m_task_reached)
        return true;

    return false;
}

void CStateMonsterSmartTerrainTask::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateSmartTerrainTaskLevelPathWalk)
    {
        SStateDataMoveToPointEx data;

        data.vertex = m_current_task->level_vertex_id();
        data.point = ai().level_graph().vertex_position(data.vertex);
        data.action.action = ACT_WALK_FWD;
        data.action.time_out = 0; // do not use time out
        data.completion_dist = 0.f; // get exactly to the point
        data.time_to_rebuild = 0; // do not rebuild
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Calm;
        data.action.sound_type = MonsterSound::eMonsterSoundIdle;
        data.action.sound_delay = object->db().m_dwIdleSndDelay;

        state->configure(data);
        return;
    }

    if (current_substate == eStateSmartTerrainTaskWaitCapture)
    {
        SStateDataAction data;

        data.action = ACT_REST;
        data.sound_type = MonsterSound::eMonsterSoundIdle;
        data.sound_delay = object->db().m_dwIdleSndDelay;
        data.time_out = 0;

        state->configure(data);
        return;
    }
}

void CStateMonsterSmartTerrainTask::reselect_state()
{
    if (prev_substate == u32(-1))
    {
        if (get_state(eStateSmartTerrainTaskGamePathWalk)->check_start_conditions())
        {
            select_state(eStateSmartTerrainTaskGamePathWalk);
        }
        else
        {
            select_state(eStateSmartTerrainTaskLevelPathWalk);
        }
        return;
    }

    if (prev_substate == eStateSmartTerrainTaskGamePathWalk)
    {
        select_state(eStateSmartTerrainTaskLevelPathWalk);
        return;
    }

    if (prev_substate == eStateSmartTerrainTaskLevelPathWalk)
    {
        select_state(eStateSmartTerrainTaskWaitCapture);
        return;
    }

    select_state(eStateSmartTerrainTaskWaitCapture);
}

void CStateMonsterSmartTerrainTask::check_force_state()
{
    // check smart terrain became busy
    CSE_ALifeMonsterAbstract* monster =
        smart_cast<CSE_ALifeMonsterAbstract*>(ai().alife().objects().object(object->ID()));
    VERIFY(monster);

    if ((monster->m_smart_terrain_id == 0xffff) || monster->m_task_reached)
    {
        select_state(eStateSmartTerrainTaskWaitCapture);
        return;
    }

    // check if task has changed
    CALifeSmartTerrainTask* task = monster->brain().smart_terrain().task(monster);
    if (!task || (m_current_task != task))
    {
        if (current_substate != u32(-1))
            get_state_current()->critical_finalize();

        current_substate = u32(-1);
        prev_substate = u32(-1);

        m_current_task = task;
    }
}
