// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "drives/ground_drive.h"
#include "CharacterPhysicsSupport.h"
#include "CustomMonster.h"
#include "PHMovementControl.h"
#include "level_path_manager.h"
#include "movement_manager.h"
#include "PhysicsShellHolder.h"

void GroundDrive::update()
{
    if (Device.dwTimeGlobal > m_nowhere_until)
        m_nowhere = Nowhere;
}

void GroundDrive::leads_nowhere_to(const u32 node)
{
    constexpr u32 looks_again = 5000; // ms
    m_nowhere_until = Device.dwTimeGlobal + looks_again;
    m_nowhere = node;
    body.movement().level_path().make_inactual();
}

Fvector GroundDrive::move(float dt) { return body.movement().on_frame(*this, dt); }

void GroundDrive::leave_physics()
{
    CPHMovementControl& control = *body.character_physics_support()->movement();
    if (control.CharacterExist())
        control.DestroyCharacter();
}
