// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// How a body takes blows, and how it dies (configs\engine\struck_body.ltx).
struct StruckBody
{
    shared_str lies_motion, dead_man_motion;
    shared_str shell_root;
    float shell_inertia;
    float falls_at;
    float explosion_bursts;
    u32 blow_lasts, rests_after, moved_shell_lasts;
    float heavy_blow, lightest_hint;

    void Read(const Tuning::Section& in)
    {
        in(lies_motion, "lies_motion");
        in(dead_man_motion, "dead_man_motion");
        in(shell_root, "shell_root");
        in(shell_inertia, "shell_inertia");
        in(falls_at, "falls_at");
        in(explosion_bursts, "explosion_bursts");
        in(blow_lasts, "blow_lasts");
        in(rests_after, "rests_after");
        in(moved_shell_lasts, "moved_shell_lasts");
        in(heavy_blow, "heavy_blow", .001f);
        in(lightest_hint, "lightest_hint", 0.f, 1.f);
    }
};
inline const Tuning::Table<StruckBody> g_struck_body{"engine_struck_body"};
