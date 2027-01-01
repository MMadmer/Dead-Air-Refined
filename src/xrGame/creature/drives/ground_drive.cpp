// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/drives/ground_drive.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/CustomMonster.h"
#include "object/PHMovementControl.h"
#include "level/level_path_manager.h"
#include "creature/movement_manager.h"
#include "object/PhysicsShellHolder.h"
#include "creature/drives/drives_data.h"

void GroundDrive::update()
{
    if (Device.dwTimeGlobal > m_nowhere_until)
        m_nowhere = Nowhere;
}

void GroundDrive::leads_nowhere_to(const u32 node)
{
    m_nowhere_until = Device.dwTimeGlobal + g_drives->looks_again;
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
