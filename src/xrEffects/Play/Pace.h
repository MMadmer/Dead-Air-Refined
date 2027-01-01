// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// When an effect goes on and for how long (configs\engine\effects.ltx).
#pragma once

#include "xrCore/Tuning.h"

namespace effects
{
struct PaceRules
{
    float longest_tick;                        // seconds: a longer wait is lived through in several
    u32 most_ticks, warm_ticks;                // of one instance in a frame, of one that begins as if it had been there for long
    float warm_rate_most;                      // steps a second
    float small_size, tiny_size;               // of the picture's height
    u32 small_every, tiny_every, unseen_every; // frames

    void Read(const Tuning::Section& in)
    {
        in(longest_tick, "longest_tick", 0.001f);
        in(most_ticks, "most_ticks", 1);
        in(warm_ticks, "warm_ticks", 1);
        in(warm_rate_most, "warm_rate_most", 1.f);
        in(small_size, "small");
        in(tiny_size, "tiny");
        in(small_every, "small_every", 1);
        in(tiny_every, "tiny_every", 1);
        in(unseen_every, "unseen_every", 1);
    }
};
inline const Tuning::Table<PaceRules> g_effect_pace{"engine_effects_pace"};
} // namespace effects
