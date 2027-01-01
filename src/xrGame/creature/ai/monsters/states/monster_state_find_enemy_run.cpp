#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_find_enemy_run.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/ai/monsters/states/monster_ways.h"
#include "creature/ai/monsters/states/monster_search.h"

void CStateMonsterFindEnemyRun::initialize()
{
    inherited::initialize();

    object->path().prepare_builder();

    target_point = object->EnemyMan.get_enemy_position();
    target_vertex = object->EnemyMan.get_enemy_vertex();

    Fvector dir;
    dir.sub(target_point, object->Position());
    dir.normalize();

    Fvector test_position;
    test_position.mad(target_point, dir, g_monster_search->runs_past);

    if (ai().level_graph().valid_vertex_position(test_position))
    {
        u32 vertex_id = ai().level_graph().vertex_id(test_position);
        if (ai().level_graph().valid_vertex_id(vertex_id))
        {
            target_point = test_position;
            target_vertex = vertex_id;
        }
    }
}

void CStateMonsterFindEnemyRun::execute()
{
    object->set_action(ACT_RUN);
    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);
    object->path().set_target_point(target_point, target_vertex);
    object->path().set_rebuild_time(0);
    object->path().set_use_covers();
    const WayCovers& covers = *g_way_covers;
    object->path().set_cover_params(
        covers.cover_away.x, covers.cover_away.y, covers.cover_deviation, covers.cover_radius);
    object->path().set_try_min_time(false);
    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
}

bool CStateMonsterFindEnemyRun::check_completion()
{
    if ((object->ai_location().level_vertex_id() == target_vertex) &&
        !object->control().path_builder().is_moving_on_path())
        return true;

    return false;
}
