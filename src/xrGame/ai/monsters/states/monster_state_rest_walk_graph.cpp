#include "StdAfx.h"
#include "ai/monsters/states/monster_state_rest_walk_graph.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/control_path_builder_base.h"
#include "ai/monsters/monster_sound_defs.h"

void CStateMonsterRestWalkGraph::execute()
{
    object->path().detour_graph_points();
    object->set_action(ACT_WALK_FWD);
    object->set_state_sound(MonsterSound::eMonsterSoundIdle);
}
