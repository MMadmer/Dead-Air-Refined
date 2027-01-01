// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the traced reflections (da_rt_passes.cpp) and the screen's own (r4_rendertarget_phase_ssr.cpp) answer alike: which
// surface mirrors, and how widely.

#pragma once

#include "xrCore/Tuning.h"

namespace xray::render
{
struct GlossLook
{
    float least{}, full{}; // the lowest gloss that mirrors, the gloss of the full weight
    float spread{}; // of a rough surface's rays, tangent per roughness squared

    void Read(const Tuning::Section& in)
    {
        in(least, "least");
        in(full, "full");
        in(spread, "spread");
    }
};
inline const Tuning::Table<GlossLook> g_gloss_look{"engine_glossy_reflections"};

// A level whose deepest puddle holds less mirrors nothing (r3\da_puddles.h has the same).
inline constexpr float da_least_pool = 0.01f;
} // namespace xray::render
