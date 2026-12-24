// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "drives/ground_drive.h"
#include "CharacterPhysicsSupport.h"
#include "CustomMonster.h"
#include "PHMovementControl.h"
#include "movement_manager.h"

Fvector GroundDrive::move(float dt) { return body.movement().on_frame(*this, dt); }

void GroundDrive::leave_physics()
{
    CPHMovementControl& control = *body.character_physics_support()->movement();
    if (control.CharacterExist())
        control.DestroyCharacter();
}
