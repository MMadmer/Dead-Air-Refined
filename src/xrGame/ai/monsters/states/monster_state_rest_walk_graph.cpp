#include "StdAfx.h"
#include "ai/monsters/states/monster_state_rest_walk_graph.h"
#include "ai/monsters/state_monster.h"

void CStateMonsterRestWalkGraph::execute()
{
    object->path().detour_graph_points();
    object->set_action(ACT_WALK_FWD);
    object->set_state_sound(MonsterSound::eMonsterSoundIdle);
}
