// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

// What a file of motions says of one, and a module's description of a model may say otherwise.
enum ESMFlags
{
    esmFX = 1 << 0,
    esmStopAtEnd = 1 << 1,
    esmNoMix = 1 << 2,
    esmSyncPart = 1 << 3,
    esmUseFootSteps = 1 << 4,
    esmRootMover = 1 << 5,
    esmIdle = 1 << 6,
    esmUseWeaponBone = 1 << 7,
};
