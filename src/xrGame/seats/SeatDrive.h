// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrNav/Vehicle.h"
#include "xrEngine/Feel_Touch.h"

// What a driver knows in a frame of the object he drives. Its host tells him (SeatHost::drive_of).
struct SeatDrive
{
    Nav::Vehicle vehicle;
    Fvector position{}; // on the ground under the middle of the rear axle
    Fvector ahead{0.f, 0.f, 1.f};
    float speed{}; // along it, metres a second, less than zero backwards
    float steer{}; // how its wheels stand, as ControlIntent says it
    float lights{}; // metres its lights reach; 0: it has none that work
    bool lights_burn{};
    bool engine_runs{};
};
