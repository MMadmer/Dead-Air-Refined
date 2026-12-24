// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Goes by the ways of the ground: the movement manager finds and keeps them, the drive carries the body along.
#pragma once

#include "creature_drive.h"

class XR_NOVTABLE GroundDrive : public CreatureDrive
{
protected:
    // For who is no character of the physics.
    void leave_physics();

public:
    using CreatureDrive::CreatureDrive;

    Fvector move(float dt) final;

    // A frame along the line there is, at the speed the movement manager is asked for.
    virtual Fvector follow(float dt) = 0;
    // Whether a shut door and a mover that crosses the way stop it.
    [[nodiscard]] virtual bool held_up() const = 0;
};
