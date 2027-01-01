// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// configs\engine\loading_pace.ltx: how the time of a loading is shared out.
struct LoadingPace
{
    u32 draw_every, rest;
    u32 in_play, behind_screen;
    u32 worth_telling;

    void Read(const Tuning::Section& in)
    {
        in(draw_every, "draw_every", 1);
        in(rest, "rest");
        in(in_play, "in_play");
        in(behind_screen, "behind_screen");
        in(worth_telling, "worth_telling");
    }
};
inline const Tuning::Table<LoadingPace> g_loading_pace{"engine_loading_pace"};
