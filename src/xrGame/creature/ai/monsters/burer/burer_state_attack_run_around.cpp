#include "StdAfx.h"
#include "creature/ai/monsters/burer/burer_state_attack_run_around.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state.h"
#include "object/GameObject.h"

static constexpr float run_around_step = 10.f; // m

CStateBurerAttackRunAround::CStateBurerAttackRunAround(CBaseMonster* monster)
    : inherited(monster), m_longest(pSettings->read_if_exists<u32>(monster->cNameSect(), "max_runaway_time", 5000))
{
}

void CStateBurerAttackRunAround::initialize()
{
    inherited::initialize();

    time_started = Device.dwTimeGlobal;
    dest_direction.set(0.f, 0.f, 0.f);

    // select point
    Fvector dir_to_enemy, dir_from_enemy;
    dir_to_enemy.sub(object->EnemyMan.known_position(), object->Position());
    dir_to_enemy.normalize();

    dir_from_enemy.sub(object->Position(), object->EnemyMan.known_position());
    dir_from_enemy.normalize();

    const float dist = object->Position().distance_to(object->EnemyMan.known_position());

    if (dist > 30.f)
    { // towards the enemy
        selected_point.mad(object->Position(), dir_to_enemy, run_around_step);
    }
    else if ((dist < 20.f) && (dist > 4.f))
    { // away from the enemy
        selected_point.mad(object->Position(), dir_from_enemy, run_around_step);
        dest_direction.sub(object->EnemyMan.known_position(), selected_point);
        dest_direction.normalize();
    }
    else
    { // anywhere near
        selected_point = random_position(object->Position(), run_around_step);
        dest_direction.sub(object->EnemyMan.known_position(), selected_point);
        dest_direction.normalize();
    }

    object->path().prepare_builder();
}

void CStateBurerAttackRunAround::execute()
{
    if (!fis_zero(dest_direction.square_magnitude()))
    {
        object->path().set_use_dest_orient(true);
        object->path().set_dest_direction(dest_direction);
    }
    else
        object->path().set_use_dest_orient(false);

    object->set_action(ACT_RUN);
    object->path().set_target_point(selected_point);
    object->path().set_generic_parameters();
    object->path().set_use_covers(false);

    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
}

bool CStateBurerAttackRunAround::check_start_conditions() { return true; }
bool CStateBurerAttackRunAround::check_completion()
{
    if ((time_started + m_longest < Device.dwTimeGlobal) ||
        (object->control().path_builder().is_moving_on_path() && object->control().path_builder().is_path_end(2.f)))
    {
        object->dir().face_target(object->EnemyMan.known_position());
        return true;
    }

    return false;
}
