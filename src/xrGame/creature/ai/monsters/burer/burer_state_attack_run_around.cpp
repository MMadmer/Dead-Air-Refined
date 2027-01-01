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
#include "xrCore/Tuning.h"

namespace
{
struct BurerRunning
{
    float step, comes_near_beyond;
    Fvector2 goes_away_within;
    float way_end;
    u32 max_runaway_time;
    void Read(const Tuning::Section& in)
    {
        in(step, "step");
        in(comes_near_beyond, "comes_near_beyond");
        in(goes_away_within, "goes_away_within", 0.f, 10000.f);
        in(way_end, "way_end");
        in(max_runaway_time, "max_runaway_time");
    }
};
const Tuning::Table<BurerRunning> g_burer_running{"engine_burer_running"};
} // namespace

CStateBurerAttackRunAround::CStateBurerAttackRunAround(CBaseMonster* monster)
    : inherited(monster), m_longest(pSettings->read_if_exists<u32>(
                              monster->cNameSect(), "max_runaway_time", g_burer_running->max_runaway_time))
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

    const BurerRunning& rules = *g_burer_running;
    if (dist > rules.comes_near_beyond)
    { // towards the enemy
        selected_point.mad(object->Position(), dir_to_enemy, rules.step);
    }
    else if ((dist < rules.goes_away_within.y) && (dist > rules.goes_away_within.x))
    { // away from the enemy
        selected_point.mad(object->Position(), dir_from_enemy, rules.step);
        dest_direction.sub(object->EnemyMan.known_position(), selected_point);
        dest_direction.normalize();
    }
    else
    { // anywhere near
        selected_point = random_position(object->Position(), rules.step);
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
        (object->control().path_builder().is_moving_on_path() &&
            object->control().path_builder().is_path_end(g_burer_running->way_end)))
    {
        object->dir().face_target(object->EnemyMan.known_position());
        return true;
    }

    return false;
}
