#include "StdAfx.h"
#include "creature/ai/monsters/pseudodog/psy_dog_state_psy_attack_hide.h"
#include "base/ai_space.h"
#include "creature/cover_point.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "creature/sound_player.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/ai/monsters/states/monster_ways.h"

void CStatePsyDogHide::initialize()
{
    inherited::initialize();

    select_target_point();
    object->path().prepare_builder();
}

void CStatePsyDogHide::execute()
{
    object->set_action(ACT_RUN);
    object->path().set_target_point(target.position, target.node);
    object->path().set_rebuild_time(0);
    object->path().set_distance_to_end(0);
    object->path().set_use_covers(false);

    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);

    object->sound().play(MonsterSound::eMonsterSoundAggressive, 0, 0, object->db().m_dwAttackSndDelay);
}

bool CStatePsyDogHide::check_start_conditions() { return true; }
bool CStatePsyDogHide::check_completion()
{
    return ((object->ai_location().level_vertex_id() == target.node) &&
        !object->control().path_builder().is_moving_on_path());
}

void CStatePsyDogHide::select_target_point()
{
    const MonsterWays& ways = *g_monster_ways;
    const CCoverPoint* point =
        object->CoverMan->find_cover(object->EnemyMan.get_enemy_position(), ways.hides.x, ways.hides.y);
    if (point && (object->Position().distance_to(point->position()) > ways.hides_from))
    {
        target.node = point->level_vertex_id();
        target.position = point->position();
    }
    else
    {
        const CCoverPoint* point = object->CoverMan->find_cover(object->Position(), ways.hides.x, ways.hides.y);
        if (point && (object->Position().distance_to(point->position()) > ways.hides_from))
        {
            target.node = point->level_vertex_id();
            target.position = point->position();
        }
        else
        {
            target.node = 0;
            target.position = ai().level_graph().vertex_position(target.node);
        }
    }
}
