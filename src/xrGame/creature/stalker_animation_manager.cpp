////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_manager.cpp
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_animation_manager.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/stalker_animation_data_storage.h"
#include "creature/stalker_animation_data.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/ai/ai_monsters_anims.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "creature/stalker_animation_state.h"
#include "creature/stalker_movement_manager_base.h"
#include "base/character_definitions.h"

// TODO:
// stalker animation manager consists of 5 independent managers,
// they should be represented with the different classes:
//    * head
//    * torso
//    * legs
//    * globals
//    * script

CStalkerAnimationManager::CStalkerAnimationManager(CAI_Stalker* object)
    : m_global(object), m_head(object), m_torso(object), m_legs(object), m_script(object), m_object(object),
      m_matcher(*object)
{
}

void CStalkerAnimationManager::reinit()
{
    m_direction_since = 0;
    m_current_direction = eMovementDirectionForward;
    m_previous_speed_direction = eMovementDirectionForward;

    m_change_direction_time = 0;
    m_looking_back = 0;

    m_no_move_actual = false;

    m_script_animations.clear();

    m_global.reset();
    m_head.reset();
    m_torso.reset();
    leave_legs();
    m_script.reset();

    m_legs.step_dependence(true);
    m_global.step_dependence(true);
    m_script.step_dependence(true);

    m_global.global_animation(true);
    m_script.global_animation(true);

    m_call_script_callback = false;
    m_call_global_callback = false;

    m_limps = false;
    m_target_speed = 0.f;
    m_last_non_zero_speed = m_target_speed;

    m_special_danger_move = false;
}

void CStalkerAnimationManager::reload()
{
    m_visual = object().Visual();

    m_crouch_state_config = object().Character().crouch_type;
    VERIFY((m_crouch_state_config == 0) || (m_crouch_state_config == 1) || (m_crouch_state_config == -1));
    m_crouch_state = m_crouch_state_config;

    m_skeleton_animated = smart_cast<IKinematicsAnimated*>(m_visual);
    VERIFY(m_skeleton_animated);

    m_data_storage = stalker_animation_data_storage().object(m_skeleton_animated);
    VERIFY(m_data_storage);

    m_gaits_known = false;
    m_torso_steps.invalidate();
    m_matcher.model(m_skeleton_animated);

    if (!object().g_Alive())
        return;

    VERIFY(!m_data_storage->m_head_animations.A.empty());
    u16 bone_part = m_skeleton_animated->LL_GetMotionDef(m_data_storage->m_head_animations.A.front())->bone_or_part;
    VERIFY(bone_part != BI_NONE);
    m_script_bone_part_mask = CStalkerAnimationPair::all_bone_parts ^ (1 << bone_part);

    declare_bone_turns();
};

void CStalkerAnimationManager::leave_model()
{
    m_global.reset();
    m_head.reset();
    m_torso.reset();
    leave_legs();
    m_script.reset();

    m_matcher.model(nullptr);
    m_visual = nullptr;
    m_skeleton_animated = nullptr;
    m_data_storage = nullptr;
    m_torso_steps.invalidate();
    std::ranges::fill(m_bone_turns, poses::LayerId{});
}
