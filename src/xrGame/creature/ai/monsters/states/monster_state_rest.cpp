#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_rest.h"
#include "creature/ai/monsters/anomaly_detector.h"
#include "creature/ai/monsters/brain_rows.h"
#include "creature/ai/monsters/states/monster_state_home_point_rest.h"
#include "creature/ai/monsters/states/monster_state_rest_fun.h"
#include "creature/ai/monsters/states/monster_state_rest_idle.h"
#include "creature/ai/monsters/states/monster_state_rest_round.h"
#include "creature/ai/monsters/states/monster_state_rest_sleep.h"
#include "creature/ai/monsters/states/monster_state_rest_walk_graph.h"
#include "creature/ai/monsters/states/monster_state_smart_terrain_task.h"
#include "creature/ai/monsters/states/monster_state_squad_rest.h"
#include "creature/ai/monsters/states/monster_state_squad_rest_follow.h"
#include "creature/ai/monsters/states/state_move_to_restrictor.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"

static constexpr TTime lie_time = 60000; // ms
static constexpr TTime stroll_time = 30000; // ms

std::span<const StateNode> CStateMonsterRest::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRestSleep>(eStateRest_Sleep),
        state_node<CStateMonsterRestWalkGraph>(eStateRest_WalkGraphPoint),
        state_node<CStateMonsterRestIdle>(eStateRest_Idle),
        state_node<CStateMonsterRestFun>(eStateRest_Fun),
        state_node<CStateMonsterSquadRest>(eStateSquad_Rest),
        state_node<CStateMonsterSquadRestFollow>(eStateSquad_RestFollow),
        state_node<CStateMonsterMoveToRestrictor>(eStateCustomMoveToRestrictor),
        state_node<CStateMonsterRestMoveToHomePoint>(eStateRest_MoveToHomePoint),
        state_node<CStateMonsterSmartTerrainTask>(eStateSmartTerrainTask),
        state_node<CStateMonsterRestRound>(eStateRest_Round),
    };
    return nodes;
}

std::span<const Skills::Row> CStateMonsterRest::rows() const { return BrainRows::rest; }

void CStateMonsterRest::initialize()
{
    inherited::initialize();

    m_lay_down = Random.randI(2) ? 0 : time();
    object->anomaly_detector().activate();
}

void CStateMonsterRest::finalize()
{
    inherited::finalize();
    object->anomaly_detector().deactivate();
}

void CStateMonsterRest::critical_finalize()
{
    inherited::critical_finalize();
    object->anomaly_detector().deactivate();
}

bool CStateMonsterRest::holds(const Skills::Condition& condition)
{
    if (condition.word != Skills::Word::strolls)
        return inherited::holds(condition);

    // It lies, walks along the graph and lies down again.
    if (m_lay_down + lie_time > time())
        return false;
    if (m_lay_down + lie_time + stroll_time > time())
        return true;
    m_lay_down = time();
    return false;
}
