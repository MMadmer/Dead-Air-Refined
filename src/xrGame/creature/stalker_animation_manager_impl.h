////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_manager_impl.h
//	Created 	: 16.11.2003
//  Modified 	: 16.11.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation manager inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "object/CharacterPhysicsSupport.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "base/ai_monster_space.h"
#include "creature/object_handler.h"
#include "creature/stalker_movement_manager_smart_cover.h"

IC CStalkerAnimationManager::EBodyState CStalkerAnimationManager::body_state() const
{
    return (object().movement().body_state());
}

IC bool CStalkerAnimationManager::standing() const
{
    CAI_Stalker& obj = object();
    stalker_movement_manager_smart_cover& movement = obj.movement();

    if (movement.speed(obj.character_physics_support()->movement()) < EPS_L)
        return (true);

    if (eMovementTypeStand == movement.movement_type())
        return (true);

    return (false);
}

IC bool CStalkerAnimationManager::strapped(CWeapon& weapon) const
{
    return (object().CObjectHandler::weapon_strapped(&weapon));
}
