#include "StdAfx.h"
#include "creature/ai/monsters/controller/controller_state_attack.h"
#include "creature/ai/monsters/states/monster_state_attack_melee.h"
#include "creature/ai/monsters/states/monster_state_attack_run.h"
#include "creature/ai/monsters/states/monster_state_home_point_attack.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/GameObject.h"
#include "creature/ai/monsters/states/monster_attack.h"

std::span<const StateNode> CStateControllerAttack::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterAttackMoveToHomePoint>(eStateAttack_MoveToHomePoint),
        state_node<CStateMonsterAttackRun>(eStateAttack_Run),
        state_node<CStateMonsterAttackMelee>(eStateAttack_Melee),
    };
    return nodes;
}

bool CStateControllerAttack::check_home_point()
{
    if (prev_substate != eStateAttack_MoveToHomePoint)
    {
        if (get_state(eStateAttack_MoveToHomePoint)->check_start_conditions())
            return true;
    }
    else
    {
        if (!get_state(eStateAttack_MoveToHomePoint)->check_completion())
            return true;
    }

    return false;
}

void CStateControllerAttack::execute()
{
    object->anim().clear_override_animation();

    if (check_home_point())
    {
        select_state(eStateAttack_MoveToHomePoint);
        get_state_current()->execute();
        prev_substate = current_substate;
        return;
    }

    EMonsterState state_id = eStateUnknown;

    if (current_substate == eStateAttack_Melee)
    {
        if (get_state(eStateAttack_Melee)->check_completion())
            state_id = eStateAttack_Run;
        else
            state_id = eStateAttack_Melee;
    }
    else
    {
        if (get_state(eStateAttack_Melee)->check_start_conditions())
            state_id = eStateAttack_Melee;
        else
            state_id = eStateAttack_Run;
    }

    if (!object->enemy_accessible() && state_id == eStateAttack_Run)
    {
        current_substate = (u32)eStateUnknown;
        prev_substate = current_substate;

        const BodyFrame frame = object->drive().frame();
        const Fvector dir_xz = frame.flat(object->Direction());
        Fvector const enemy_pos = object->EnemyMan.known_position();
        const Fvector self_to_enemy_xz = frame.flat(enemy_pos - object->Position());

        float const angle = angle_between_vectors(dir_xz, self_to_enemy_xz);

        if (_abs(angle) > deg2rad(g_monster_attack->turns_from))
        {
            bool const rotate_right = object->control().direction().is_from_right(enemy_pos);
            object->anim().set_override_animation(rotate_right ? eAnimStandTurnRight : eAnimStandTurnLeft, 0);
            object->dir().face_target(enemy_pos);
        }

        object->set_action(ACT_STAND_IDLE);
        return;
    }

    select_state(state_id);
    get_state_current()->execute();
    prev_substate = current_substate;
}
