// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where the hands and the feet of a body are to be whatever its motions say, in the world: on a steering wheel, on pedals.
#pragma once

#include "xrCore/xrCore.h"

struct LimbHolds
{
    enum Limb : u8
    {
        LeftHand,
        RightHand,
        LeftFoot,
        RightFoot,
        Limbs,
    };

    Fmatrix places[Limbs]; // of the bone of the hand or of the foot
    u8 held{}; // a bit for each limb that has a place
    u8 turned{}; // and for each whose place says how it is turned; another one is turned as the motion has it
    u8 led{}; // and for each that goes on from the forearm, or from the shin, as the motion has the two
    float weight{1.f}; // how much of the way from where the motion has it
};
