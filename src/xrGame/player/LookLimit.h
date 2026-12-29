// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How far the player may look round in a motion of the whole body, each way from the way of the motion and from the level.
// Radians.
#pragma once

#include "xrCommon/math_funcs_inline.h"

#include <cmath>

struct LookLimit
{
    float aside{};
    float up_and_down{};

    // What there is of a turn of who looks `off` already: nearly all of it, and less and less towards the edge.
    static float Turn(float off, float turn, float most)
    {
        const float way = turn < 0.f ? -1.f : 1.f;
        const float room = most - off * way;
        return room > EPS_S ? way * room * (1.f - std::exp(-std::abs(turn) / room)) : 0.f;
    }
    // Who looked farther as the motion began is brought back, `left` of the way at a time.
    static float Back(float off, float most, float left)
    {
        const float edge = clampr(off, -most, most);
        return edge + (off - edge) * left;
    }
};
