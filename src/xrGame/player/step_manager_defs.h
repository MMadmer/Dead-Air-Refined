#pragma once

#include "xrCommon/xr_flat_map.h"
#include "player/step_clock.h"

#define MIN_LEGS_COUNT 1
#define MAX_LEGS_COUNT 4

#include "Include/xrRender/animation_motion.h"

static_assert(StepClock::most_legs == MAX_LEGS_COUNT);

struct SStepParam
{
    struct
    {
        float time; // the share of a cycle
        float power;
    } step[MAX_LEGS_COUNT];

    u8 cycles;
};

using STEPS_MAP = xr_flat_map<MotionID, SStepParam>;

enum ELegType
{
    eFrontLeft,
    eFrontRight,
    eBackRight,
    eBackLeft
};
