#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_rest_walk_graph.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_sound_defs.h"

void CStateMonsterRestWalkGraph::execute()
{
    object->path().detour_graph_points();
    object->set_action(ACT_WALK_FWD);
    object->set_state_sound(MonsterSound::eMonsterSoundIdle);
}
