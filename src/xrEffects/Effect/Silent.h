// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a setting that an .effect file does not have stands for (configs\engine\effects.ltx).
#pragma once

#include "xrCore/Tuning.h"

namespace effects
{
struct SilentEffect
{
    float most, precision;      // of an emitter: particles, steps of 1 in the cells of a grid
    float fade, unseen;         // of `distance`, seconds
    float warm_rate;            // steps a second
    float tube_turns, strips;   // of a ribbon

    void Read(const Tuning::Section& in)
    {
        in(most, "most", 1.f);
        in(precision, "precision", 1.f);
        in(fade, "fade");
        in(unseen, "unseen");
        in(warm_rate, "warm_rate", 1.f);
        in(tube_turns, "tube_turns");
        in(strips, "strips");
    }
};
inline const Tuning::Table<SilentEffect> g_silent_effect{"engine_effects_silent"};
} // namespace effects
