// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/stalker/ai_stalker.h"
#include "player/KnifeKills.h"
#include "player/PosedBody.h"

struct CAI_Stalker::HeldBody
{
    Grip grip;
    PosedBody posed;
    float weight{};
    float leaves{}; // seconds until there is nothing of the pose, once he is let go of
};
