// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

// configs\engine\loading_screen.ltx: how the bar of a loading moves, whether the game draws it or the loading screen's own
// thread does.
struct LoadingBar
{
    float ease, step;
    float back_over; // of every bar that grows from the right (window_controls.ltx)

    void Read(const Tuning::Section& in)
    {
        in(ease, "bar_ease");
        in(step, "bar_step");
        in.beside("engine_progress_bar")(back_over, "back_over");
    }
};
inline const Tuning::Table<LoadingBar> g_loading_bar{"engine_loading_picture"};
