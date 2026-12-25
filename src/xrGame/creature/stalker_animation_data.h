////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_data.h
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation data
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/stalker_animation_state.h"
#include "creature/stalker_animation_names.h"
#include "creature/ai/ai_monsters_anims.h"

class CStalkerAnimationData
{
public:
    using WEAPON_ACTIONS = CStalkerAnimationState::WEAPON_ACTIONS;
    using GLOBAL_ANIMATIONS = CAniCollection<WEAPON_ACTIONS, weapon_names>;
    using PART_ANIMATIONS = CAniCollection<CStalkerAnimationState, state_names>;
    using HEAD_ANIMATIONS = CAniFVector<head_names>;

public:
    PART_ANIMATIONS m_part_animations;
    HEAD_ANIMATIONS m_head_animations;
    GLOBAL_ANIMATIONS m_global_animations;

public:
    CStalkerAnimationData(IKinematicsAnimated* skeleton_animated);
};
