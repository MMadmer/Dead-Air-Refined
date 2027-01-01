#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_find_enemy_look.h"
#include "creature/ai/monsters/states/state_move_to_point.h"
#include "creature/ai/monsters/states/state_look_point.h"
#include "creature/ai/monsters/states/state_custom_action.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_search.h"

std::span<const StateNode> CStateMonsterFindEnemyLook::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterMoveToPoint>(eStateFindEnemy_LookAround_MoveToPoint),
        state_node<CStateMonsterCustomAction>(eStateFindEnemy_LookAround_LookAround),
        state_node<CStateMonsterLookToPoint>(eStateFindEnemy_LookAround_TurnToPoint),
    };
    return nodes;
}

void CStateMonsterFindEnemyLook::initialize()
{
    inherited::initialize();

    look_right_side = ((Random.randI(2)) ? true : false);
    current_stage = 0;
    target_point = Fvector().set(0.f, 0.f, 0.f);

    current_dir = object->Direction();
    start_position = object->Position();
}

void CStateMonsterFindEnemyLook::reselect_state()
{
    // The even stages look around, the odd ones between them go elsewhere.
    if (current_stage % 2 != 0 && current_stage < 2 * g_monster_search->turns)
    {
        float h, p;
        const CreatureDrive& drive = object->drive();
        drive.to_level(current_dir).getHP(h, p);

        h += ((look_right_side) ? (-deg(g_monster_search->turn)) : deg(g_monster_search->turn));
        current_dir = drive.from_level(Fvector().setHP(h, p).normalize());
        const Fvector2& distance = g_monster_search->distance;
        target_point.mad(start_position, current_dir, Random.randF(distance.x, distance.y));
        select_state(
            (Random.randI(2)) ? eStateFindEnemy_LookAround_MoveToPoint : eStateFindEnemy_LookAround_TurnToPoint);
    }
    else
        select_state(eStateFindEnemy_LookAround_LookAround);

    current_stage++;
}

bool CStateMonsterFindEnemyLook::check_completion()
{
    if (current_stage <= 2 * g_monster_search->turns)
        return false;
    return true;
}

void CStateMonsterFindEnemyLook::setup_substates()
{
    CState* state = get_state_current();

    if (current_substate == eStateFindEnemy_LookAround_MoveToPoint)
    {
        SStateDataMoveToPoint data;
        data.point = target_point;
        data.vertex = u32(-1);
        data.accelerated = true;
        data.braking = false;
        data.accel_type = eAT_Aggressive;
        data.action.action = ACT_RUN;
        data.action.sound_type = MonsterSound::eMonsterSoundAggressive;
        data.action.sound_delay = object->db().m_dwAttackSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateFindEnemy_LookAround_LookAround)
    {
        SStateDataAction data;

        data.action = ACT_LOOK_AROUND;
        data.time_out = g_monster_search->looks_around;
        data.sound_type = MonsterSound::eMonsterSoundAggressive;
        data.sound_delay = object->db().m_dwAttackSndDelay;

        state->configure(data);

        return;
    }

    if (current_substate == eStateFindEnemy_LookAround_TurnToPoint)
    {
        SStateDataLookToPoint data;

        data.point = target_point;
        data.action.action = ACT_STAND_IDLE;
        data.action.sound_type = MonsterSound::eMonsterSoundAggressive;
        data.action.sound_delay = object->db().m_dwAttackSndDelay;

        state->configure(data);

        return;
    }
}
