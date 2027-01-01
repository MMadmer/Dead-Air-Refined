// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The effects over the whole picture: the blur, the grain, the doubled sight, the colours (r2_rendertarget_phase_PP.cpp).

#pragma once

#include "xrCore/Tuning.h"

namespace xray::render
{
// configs\engine\screen_effects.ltx
struct ScreenEffects
{
    float least, grain_rate, grain_first;

    void Read(const Tuning::Section& in)
    {
        in(least, "least", 0.f);
        in(grain_rate, "grain_rate", EPS);
        in(grain_first, "grain_first");
    }
};
inline const Tuning::Table<ScreenEffects> g_screen_effects{"engine_screen_effects"};
} // namespace xray::render
