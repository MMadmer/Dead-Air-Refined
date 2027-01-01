// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// configs\engine\object_turns.ltx: how often the objects of a level think and move, and what of a frame that may take.
struct ObjectTurns
{
    u32 least_shortest, mean_with, told_most;
    u32 shortest, longest;
    // What the turns of a frame may take, in nanoseconds: no less than the first, and no more than the second and the turn
    // that began before it was over.
    u32 allowance_least, allowance_most;
    u32 allowance_share;
    float followed_near, followed_seen;
    float destroying;

    void Read(const Tuning::Section& in)
    {
        in(least_shortest, "least_shortest", 1);
        in(mean_with, "mean_with");
        in(told_most, "told_most", 1);
        in(shortest, "shortest");
        in(longest, "longest");
        in(allowance_least, "allowance_least");
        in(allowance_most, "allowance_most", allowance_least);
        in(allowance_share, "allowance_share");
        in(followed_near, "followed_near");
        in(followed_seen, "followed_seen");
        in(destroying, "destroying", 0.f);
    }
};
inline const Tuning::Table<ObjectTurns> g_object_turns{"engine_object_turns"};
