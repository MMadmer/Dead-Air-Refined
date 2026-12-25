// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The kinds of hits, as the physics, the server's objects and the game name them.
#pragma once

#include "xrCore/xr_types.h"

namespace ALife
{
enum EHitType : u32
{
    eHitTypeBurn = u32(0),
    eHitTypeShock,
    eHitTypeChemicalBurn,
    eHitTypeRadiation,
    eHitTypeTelepatic,
    eHitTypeWound,
    eHitTypeFireWound,
    eHitTypeStrike,
    eHitTypeExplosion,
    eHitTypeWound_2, // knife's alternative fire
    eHitTypeLightBurn,
    eHitTypePhysicStrike,
    eHitTypeMax,
};
}
