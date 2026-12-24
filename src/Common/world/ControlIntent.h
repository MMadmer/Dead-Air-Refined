// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What somebody wants an object to do in this frame: the player's devices, an AI driver or a script fill it, a mover - a
// character, a vehicle, an aircraft, a turret, a creature that is ridden - reads it. No key codes and no classes cross
// this line.
#pragma once

#include "xrCore/xrCore.h"

struct ControlIntent
{
    enum Action : u32
    {
        Fire = 1u << 0,
        AltFire = 1u << 1,
        Reload = 1u << 2,
        Handbrake = 1u << 3,
        Engine = 1u << 4,
        Lights = 1u << 5,
        Horn = 1u << 6,
        GearUp = 1u << 7,
        GearDown = 1u << 8,
        Camera = 1u << 9,
        Zoom = 1u << 10,
        Exit = 1u << 11,
        NextSeat = 1u << 12,
        Jump = 1u << 13,
        Crouch = 1u << 14,
        Sprint = 1u << 15,
    };

    Fvector2 move{}; // -1..1: x to the right, y forward
    float throttle{}; // 0..1
    float brake{}; // 0..1
    float steer{}; // -1..1, to the right
    float lift{}; // -1..1: climb, collective
    float pitch{}; // -1..1
    float roll{}; // -1..1
    Fvector2 look{}; // radians of this frame, to the right and down
    Fvector2 turn{}; // -1..1, the same at the mover's own pace: a key has no angle
    float zoom{}; // -1..1, at the mover's own pace: a view from behind comes closer
    u8 view{}; // the camera asked for by its number, from 1 on; 0 is none
    u32 held{};
    u32 pressed{};
    u32 released{};

    bool is_held(Action a) const { return held & a; }
    bool is_pressed(Action a) const { return pressed & a; }
};
