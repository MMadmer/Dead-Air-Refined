////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_state.h
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker state animations
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/ai/ai_monsters_anims.h"
#include "creature/stalker_animation_names.h"

class CStalkerAnimationState
{
public:
    using MOVEMENT_ACTIONS = CAniCollection<CAniVector, &StalkerMotionNames::ways>;
    using WEAPON_ACTIONS = CAniCollection<CAniVector, &StalkerMotionNames::weapon_actions>;
    using GLOBAL_ANIMATIONS = CAniCollection<CAniVector, &StalkerMotionNames::global>;
    using WEAPON_ANIMATIONS = CAniCollection<WEAPON_ACTIONS, &StalkerMotionNames::weapons>;
    using MOVEMENT_ANIMATIONS = CAniCollection<MOVEMENT_ACTIONS, &StalkerMotionNames::gaits>;
    using IN_PLACE_ANIMATIONS = CAniFVector<&StalkerMotionNames::in_place>;

public:
    GLOBAL_ANIMATIONS m_global;
    WEAPON_ANIMATIONS m_torso;
    MOVEMENT_ANIMATIONS m_movement;
    IN_PLACE_ANIMATIONS* m_in_place;

public:
    CStalkerAnimationState();
    CStalkerAnimationState(const CStalkerAnimationState& animations);
    virtual ~CStalkerAnimationState();
    void Load(IKinematicsAnimated* kinematics, LPCSTR base_name);
};
