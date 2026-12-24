// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "drives/ground_drive.h"
#include "CustomMonster.h"
#include "movement_manager.h"

Fvector GroundDrive::move(float dt) { return body.movement().on_frame(*this, dt); }
